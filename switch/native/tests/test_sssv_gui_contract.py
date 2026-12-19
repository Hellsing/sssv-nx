"""Source contracts for the Shipwright-style config menu and startup UI.

These checks cover the compile-time integration seams that host tests cannot
execute without libultraship/deko3d/SDL on a Switch: hidden-by-default menu,
R3 edge toggle, gameplay-input blocking, modal guard, CVar validation and
persistence without per-frame SD writes, and bounded-mode startup behavior.
"""
from __future__ import annotations

import pathlib
import re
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

    def test_menu_hidden_on_start_and_only_r3_or_startup_controls_visibility(self):
        self.assertIn('Ship::GuiWindow("", false, "SSSV Menu"', self.gui)
        self.assertIn("void SetVisibility(bool visible) override { (void)visible; }",
                      self.gui)
        self.assertIn("void ForceVisible(bool visible)", self.gui)
        self.assertIn("GuiWindow::SetVisibility(visible);", self.gui)
        self.assertIn("g_ui.game_started = false;", self.gui)
        self.assertIn("if (g_menu) g_menu->ForceVisible(false);", self.gui)
        self.assertIn("gui->SetMenu(g_menu);", self.gui)
        # Registration of the always-on FPS HUD window must not affect
        # GetMenuOrMenubarVisible().
        self.assertIn("gui->AddGuiWindow(g_hud);", self.gui)
        self.assertIn("Show FPS counter", self.gui)

    def test_r3_edge_toggle_and_modal_startup_guards(self):
        self.assertIn("static bool s_prev_r3 = false;", self.ctrl)
        self.assertIn("if (r3 && !s_prev_r3) {\n        sssv_gui_request_toggle();",
                      self.ctrl)
        self.assertIn("s_prev_r3 = r3;", self.ctrl)
        self.assertIn("RawMenuButtons()", self.ctrl)
        self.assertIn("SDL_CONTROLLER_BUTTON_RIGHTSTICK", self.ctrl)
        self.assertIn("SDL_CONTROLLER_BUTTON_LEFTSTICK", self.ctrl)
        self.assertIn("if (!g_initialized || !g_menu) return 0;", self.gui)
        self.assertIn("if (!g_ui.game_started || g_ui.mode != UI_HIDDEN) return 0;",
                      self.gui)
        self.assertIn("if (g_ui.confirm != CONFIRM_NONE || g_ui.open_confirm) return 0;",
                      self.gui)
        # External Gui toggle (Escape/GamepadBack) cannot bypass the no-op
        # SetVisibility override; R3 physical press is the only menu toggle.
        draw_menu = self.gui[self.gui.index("static void draw_menu()"):]
        self.assertNotIn("ToggleVisibility", draw_menu)

    def test_gameplay_input_blocking_and_c_up_remap(self):
        self.assertIn("if (!sssv_gui_game_input_allowed()) {", self.ctrl)
        self.assertIn("g_lusPads[i].button = 0;", self.ctrl)
        self.assertIn("constexpr uint16_t kN64CUp = 0x0008u;", self.ctrl)
        self.assertIn("g_lusPads[i].button = static_cast<uint16_t>(g_lusPads[i].button & ~kN64CUp);",
                      self.ctrl)
        self.assertIn("g_lusPads[i].button = static_cast<uint16_t>(g_lusPads[i].button | kN64CUp);",
                      self.ctrl)
        # Existing Minus+ZR exit-combo suppression must remain intact.
        self.assertIn("suppress_r", self.ctrl)
        self.assertIn("kN64RButton", self.ctrl)
        self.assertIn("return sssv_gui_gameplay_active() && !(g_menu && g_menu->IsVisible()) ? 1 : 0;",
                      self.gui)
        self.assertIn('c->GetInteger("gControlNav", 1) != 1', self.gui)
        self.assertIn('c->SetInteger("gControlNav", 1);', self.gui)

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
        # Speech is explicitly documented as unavailable as a separate bus.
        self.assertIn("Speech has no independent bus", self.gui)
        # Real supported graphics options are applied to the existing CVar.
        self.assertIn('kCvarLowResLegacy = "gLowResMode"', self.gui)
        self.assertIn("apply_graphics_now();", self.gui)
        # Audio controls call the native AL gain hook.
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
                     "{kCvarDeadzone, 25, 0, 50}",
                     "{kCvarMenuScale, 100, 75, 150}",
                     "{kCvarMenuOpacity, 92, 50, 100}",
                     "{kCvarRenderMode, 0, 0, 3}"):
            self.assertIn(spec, self.gui)
        # Save is only requested via mark_saved (deferred to EndDraw), startup
        # migration/repair or shutdown; slider changes mark dirty and commit on
        # deactivation. No Save call sits inside per-frame draw helpers.
        self.assertIn("->SaveConsoleVariablesNextFrame();", self.gui)
        self.assertIn("if (ImGui::IsItemDeactivatedAfterEdit() && g_ui.dirty) mark_saved();",
                      self.gui)
        start = self.gui.index("static void draw_menu()")
        end = self.gui.index("static void draw_category()")
        self.assertLess(start, end)
        body = self.gui[start:end]
        self.assertNotIn("->Save()", body)
        self.assertNotIn("SaveConsoleVariablesNextFrame()", body)
        # Deferred saves are requested by discrete controls/slider release and
        # shutdown; per-frame drawing never calls Config::Save directly.
        self.assertGreaterEqual(self.gui.count("mark_saved();"), 6)
        self.assertIn("if (g_ui.dirty && c != nullptr && c->GetConsoleVariables() != nullptr)", self.gui)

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
        self.assertIn("sssvnx_asset_store_boot(", self.startup)
        self.assertIn("sssv_gui_begin_gameplay();", self.startup)
        self.assertIn("sssv_gui_take_rebuild_request(0)", self.startup)
        self.assertIn("sssv_gui_take_rebuild_request(1)", self.startup)
        self.assertIn("sssv_native_startup_prepare(bounded, SSSVNX_GAME_ARCHIVE_PATH)",
                      self.main)
        self.assertIn("sssv_gui_init()", self.main)
        self.assertIn("sssv_gui_shutdown();", (SRC / "lus_platform.cpp").read_text(encoding="utf-8"))
        self.assertIn("sssv_gui_apply_audio_settings();", self.glue)
        self.assertIn("facts.pre_boot_exit", self.main)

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
