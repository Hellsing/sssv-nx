"""Static contract for the Session-31 linked crash-log gate.

The final ELF links LUS's strong __libnx_exception_handler / 32 KiB
__nx_exception_stack, whose NetLogWrite checks sNetLog == Connected. The
project owns nxlink and skips PreInitPhase, so the gate stays closed. This
test pins the source facts in the pinned checkout and project files.
"""

from __future__ import annotations

import pathlib
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
PIN_LUS = REPO.parent / "sssv-native" / "libultraship-nx"
SRC = REPO / "switch" / "native" / "src"


class CrashLogGateContract(unittest.TestCase):
    def test_pinned_lus_gate_and_provider(self):
        path = PIN_LUS / "src" / "ship" / "port" / "switch" / "SwitchImpl.cpp"
        if not path.is_file():
            self.skipTest("pinned libultraship checkout not present")
        text = path.read_text(encoding="utf-8", errors="replace")
        self.assertIn("if (sNetLog.load() != NetLogState::Connected) {", text)
        self.assertIn("static void NetLogWrite(const char* fmt, ...)", text)
        self.assertIn("void __libnx_exception_handler(ThreadExceptionDump* ctx)", text)
        self.assertIn("NetLogWrite(\"[crash] exception", text)
        self.assertIn("u8 __nx_exception_stack[0x8000];", text)
        self.assertIn("u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);", text)
        self.assertIn("StartNetLog();", text)
        self.assertIn("case PreInitPhase:", text)

    @staticmethod
    def _strip_c_comments(text: str) -> str:
        import re
        text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        text = re.sub(r"//[^\n]*", "", text)
        return text

    def test_project_skips_preinit_and_owns_single_socket(self):
        lus = self._strip_c_comments(
            (SRC / "lus_platform.cpp").read_text(encoding="utf-8"))
        platform = self._strip_c_comments(
            (SRC / "platform_switch.c").read_text(encoding="utf-8"))
        self.assertNotIn("Switch::Init", lus)
        self.assertNotIn("Ship::Switch::Init", lus)
        self.assertIn("socketInitializeDefault()", platform)
        self.assertIn("nxlinkStdio()", platform)
        self.assertEqual(platform.count("socketInitializeDefault()"), 1)
        self.assertEqual(platform.count("nxlinkStdio()"), 1)
        # No profiler/PreInit/exception-handler changes or second owner.
        for forbidden in ("PreInitPhase", "__libnx_exception_handler",
                          "__nx_exception_stack"):
            self.assertNotIn(forbidden, lus)
            self.assertNotIn(forbidden, platform)
        # Snapshot observer also never installs/uses the exception path.
        snap = (SRC / "native_snapshot_switch.cpp").read_text(encoding="utf-8")
        for forbidden in ("__libnx_exception_handler", "__nx_exception_stack",
                          "socketInitialize", "nxlinkStdio"):
            self.assertNotIn(forbidden, snap)


if __name__ == "__main__":
    unittest.main()
