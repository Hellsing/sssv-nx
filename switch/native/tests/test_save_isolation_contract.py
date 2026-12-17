"""Source contracts for the isolated disposable save path (N07/session 43).

The game must never write owner save data for the autonomous gameplay run.
The native EEPROM implementation is project-owned, uses a strictly validated
m04-* identifier mapped under /switch/sssv-game/saves/, and preserves the
original cwd-relative ./default.sav behavior when no selector is supplied.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
HIL_RUNNER = REPO / "tools" / "hil" / "nxlink_runner.py"


class SaveIsolationContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header_ep = (SRC / "sssvnx_eeprom.h").read_text(encoding="utf-8") \
            if (SRC / "sssvnx_eeprom.h").is_file() else ""
        cls.core = (SRC / "sssvnx_eeprom.c").read_text(encoding="utf-8") \
            if (SRC / "sssvnx_eeprom.c").is_file() else ""
        cls.switch_glue = (SRC / "eeprom_switch.c").read_text(encoding="utf-8") \
            if (SRC / "eeprom_switch.c").is_file() else ""
        cls.policy = (SRC / "save_id_policy.h").read_text(encoding="utf-8") \
            if (SRC / "save_id_policy.h").is_file() else ""
        cls.cmake = CMAKE.read_text(encoding="utf-8")
        cls.main = (SRC / "native_main.cpp").read_text(encoding="utf-8")
        cls.glue = (SRC / "game_glue.cpp").read_text(encoding="utf-8")
        cls.hil_runner = HIL_RUNNER.read_text(encoding="utf-8")

    def test_portable_eeprom_core_exists_and_preserves_default_path(self):
        self.assertTrue(self.header_ep, "sssvnx_eeprom.h missing")
        self.assertTrue(self.core, "sssvnx_eeprom.c missing")
        for symbol in ("sssv_eeprom_store_select_isolated",
                       "sssv_eeprom_read_block", "sssv_eeprom_write_block",
                       "sssv_eeprom_build_paths", "sssv_eeprom_store_report"):
            self.assertIn(symbol, self.header_ep)
        self.assertIn('#define SSSV_EEPROM_FILE_BYTES 512', self.header_ep)
        self.assertIn('"./default.sav"', self.core)
        self.assertIn("sdmc:/switch/sssv-game/saves/", self.core)
        self.assertIn("/switch/sssv-game/saves/", self.core)
        self.assertIn("default.sav", self.core)
        # The portable core is host-testable and must not include console APIs.
        self.assertNotIn("<switch.h>", self.core)
        # Exact libultraship read-modify-write/write semantics.
        self.assertIn("fread", self.core)
        self.assertIn("fwrite", self.core)
        self.assertIn("if (address != 0u || length != SSSV_EEPROM_FILE_BYTES)", self.core)

    def test_save_id_policy_is_strict_and_shared(self):
        self.assertTrue(self.policy, "save_id_policy.h missing")
        self.assertIn("m04-", self.policy)
        self.assertIn("sssv_save_id_valid", self.policy)
        self.assertIn("SSSV_SAVE_ID_MAX", self.policy)

    def test_switch_glue_defines_eeprom_symbols_and_prepares_isolated_dir(self):
        self.assertTrue(self.switch_glue, "eeprom_switch.c missing")
        for symbol in ("osEepromProbe", "osEepromLongRead",
                       "osEepromLongWrite", "osEepromRead", "osEepromWrite"):
            self.assertIn(symbol, self.switch_glue)
        self.assertIn("fsOpenSdCardFileSystem", self.switch_glue)
        self.assertIn("fsFsCreateDirectory", self.switch_glue)
        self.assertIn("sssv_native_save_prepare", self.switch_glue)

    def test_cmake_renames_lus_eeprom_and_links_owned_implementation(self):
        for rename in ("osEepromProbe=lus_osEepromProbe",
                       "osEepromLongRead=lus_osEepromLongRead",
                       "osEepromLongWrite=lus_osEepromLongWrite",
                       "osEepromRead=lus_osEepromRead",
                       "osEepromWrite=lus_osEepromWrite"):
            self.assertIn(rename, self.cmake)
        self.assertIn("src/sssvnx_eeprom.c", self.cmake)
        self.assertIn("src/eeprom_switch.c", self.cmake)

    def test_native_main_selects_save_before_boot_and_fails_closed(self):
        self.assertIn('has_save_id', self.main)
        self.assertIn("sssv_eeprom_store_select_isolated(launch.save_id)",
                      self.main)
        self.assertIn("sssv_native_save_prepare()", self.main)
        self.assertIn("SSSV_NATIVE_SAVE mode=%s id=%s path=%s ok=%d",
                      self.main)
        self.assertIn('"save-isolation"', self.main)
        self.assertIn("sssv_eeprom_io_failed()", self.main)
        self.assertIn('"save-io"', self.main)
        self.assertLess(self.main.index("sssv_eeprom_store_select_isolated("),
                        self.main.index("sssv_native_game_boot()"))
        self.assertIn("sssv_eeprom_store_report()", self.glue)
        self.assertIn("sssv_eeprom_io_failed()", self.glue)

    def test_hil_grammar_accepts_only_strict_save_ids(self):
        self.assertIn("validate_save_id", self.hil_runner)
        self.assertIn("--save-id=", self.hil_runner)
        self.assertRegex(self.hil_runner,
                         r"m04-\[A-Za-z0-9\]\[A-Za-z0-9\._-\]\{0,31\}")
        self.assertIn("duplicate --save-id", self.hil_runner)


if __name__ == "__main__":
    unittest.main()
