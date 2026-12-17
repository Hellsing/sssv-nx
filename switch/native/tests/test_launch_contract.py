"""Source contracts for the session-42 standalone launch and exit wiring.

These are static regressions for integration points that cannot be compiled
without libnx/libultraship on the host:

* platform-init owns the single libnx pad configuration (before LUS/SDL) and
  the main-loop exit poll never reconfigures global HID state;
* normal-mode loop/window-exit/diagnostic identity wiring in native_main.cpp;
* SDK window liveness is read without calling appletMainLoop() a second time;
* promoted 64-bit game/session counters stay 64-bit through report/formatters.
"""

from __future__ import annotations

import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"


def extract_function(text: str, signature: str) -> str:
    start = text.index(signature)
    brace = text.index("{", start)
    depth = 0
    for index in range(brace, len(text)):
        char = text[index]
        if char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                return text[start:index + 1]
    raise AssertionError(f"unterminated function: {signature}")


class LaunchContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.platform = (SRC / "platform_switch.c").read_text(encoding="utf-8")
        cls.main = (SRC / "native_main.cpp").read_text(encoding="utf-8")
        cls.lus = (SRC / "lus_platform.cpp").read_text(encoding="utf-8")
        cls.gfx = (SRC / "gfx_submit.cpp").read_text(encoding="utf-8")
        cls.scene = (SRC / "scene_observe.c").read_text(encoding="utf-8")
        cls.scene_h = (COMPAT / "sssvnx_scene_observe.h").read_text(
            encoding="utf-8")

    def test_pad_configuration_is_owned_by_platform_init_not_exit_poll(self):
        init = extract_function(
            self.platform, "int sssv_native_platform_init(")
        poll = extract_function(
            self.platform, "int sssv_native_platform_poll_user_exit(")
        self.assertIn("padConfigureInput(8, HidNpadStyleSet_NpadStandard)",
                      init)
        self.assertIn("padInitializeDefault(&g_exit_pad)", init)
        self.assertNotIn("padConfigureInput", poll,
                         "exit poll must not reconfigure global HID state")
        self.assertIn("padUpdate(&g_exit_pad)", poll)
        self.assertIn("padGetButtons(&g_exit_pad)", poll)
        self.assertIn("sssv_exit_combo_buttons_held(", poll)
        self.assertIn("HidNpadButton_Minus", poll)
        self.assertIn("HidNpadButton_ZR", poll)
        self.assertIn("sssv_exit_combo_step(&g_exit_combo, combo_held)",
                      poll)
        self.assertIn("g_exit_combo_held = combo_held", poll)
        self.assertIn("sssv_native_platform_exit_combo_held", self.platform)

    def test_normal_loop_mode_and_exit_wiring(self):
        body = extract_function(self.main, "int main(")
        self.assertIn("Clock::time_point::max()", body)
        self.assertIn("std::chrono::seconds(options.seconds)", body)
        self.assertIn("sssv_native_lus_running() == 0", body)
        self.assertIn("sssv_native_platform_poll_user_exit() != 0", body)
        # The exit poll must run before the frame's input pump so the combo is
        # known before LUS publishes N64 buttons for that frame.
        self.assertLess(body.index("sssv_native_platform_poll_user_exit() != 0"),
                        body.index("sssv_native_game_run_frame()"))
        self.assertIn("SSSV_RUN_END_PLATFORM_REQUEST", body)
        self.assertIn("SSSV_RUN_END_USER_REQUEST", body)
        self.assertIn("SSSV_RUN_END_BOUNDED_DEADLINE", body)
        self.assertIn(
            'SSSV_NATIVE_MODE mode=%s seconds=%d stall_seconds=%d run_id=%s',
            body)
        self.assertIn('SSSV_NATIVE_ARGS reject=%s', body)
        self.assertIn('SSSV_NATIVE_EXIT_REQUEST reason=%s', body)
        self.assertIn('SSSV_NATIVE_VERDICT %s reason=%s', body)
        self.assertIn('APP_EXIT=clean', body)
        self.assertIn(
            'SSSV_NATIVE_ENGINE libultraship=skipped reason=invalid-args',
            body)
        self.assertIn("if (bounded && last_game_frames > 0 &&", body)
        # Diagnostic RUN_ID identity must use the same pre-main parser that
        # writes the durable log header, so invalid sibling args cannot
        # disagree with the header.
        self.assertIn("sssv_diag_parse_run_id(argc, argv,", body)
        self.assertNotIn("exit_logged", body)

    def test_lus_running_reads_sdk_window_without_second_applet_poll(self):
        body = extract_function(
            self.lus, 'extern "C" int sssv_native_lus_running(void)')
        self.assertIn("window->IsRunning()", body)
        self.assertNotIn("appletMainLoop();", body)
        self.assertNotIn("appletMainLoop(", body.replace(
            "calls appletMainLoop() (SWITCH_PumpEvents)", ""))

    def test_game_and_scene_frame_counters_are_64_bit(self):
        self.assertIn("uint64_t g_game_frames;", self.gfx)
        controller = (SRC / "controller_bridge.cpp").read_text(encoding="utf-8")
        self.assertIn("sssv_native_platform_exit_combo_held()", controller)
        self.assertIn("kN64RButton", controller)
        self.assertIn(
            "extern \"C\" uint64_t sssv_native_game_frames(void) {\n"
            "    return g_game_frames;\n}", self.gfx)
        self.assertIn('frames=%llu', self.gfx)
        self.assertIn("(unsigned long long)g_game_frames", self.gfx)
        self.assertIn("(unsigned long long)game_frame", self.scene)
        self.assertIn("uint64_t game_frame", self.scene)
        self.assertIn("uint64_t game_frame", self.scene_h)
        self.assertNotIn("frame=%u", self.scene)


if __name__ == "__main__":
    unittest.main()
