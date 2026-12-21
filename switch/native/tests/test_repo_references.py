"""Repository reference-hygiene contract for the sssv-nx cleanup."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "tools" / "hygiene"))
import check_references as hygiene  # noqa: E402


class RepoReferenceHygieneTest(unittest.TestCase):
    def test_active_references_are_clean(self):
        violations = hygiene.run(REPO)
        self.assertEqual(violations, [], violations[:5])

    def test_active_documentation_links_resolve(self):
        self.assertTrue((REPO / "README.md").is_file())
        self.assertTrue((REPO / "assets" / "logo" / "sssv-nx-banner.jpg").is_file())
        self.assertTrue((REPO / "assets" / "logo" / "sssv-nx-icon.jpg").is_file())
        self.assertEqual(hygiene.check_links(REPO), [])

    def test_scanner_flags_active_files_but_allows_history(self):
        bad = ("SSSVRecomp-NX /switch/sssvnx-game /switch/sssv-game/sssv-nx.nro\n"
               "sdmc:/switch/sssv/rom.z64 sssvnx-native.nro /switch/SSSVRecomp/\n")
        active = hygiene.scan_text("switch/native/src/example.c", bad)
        keys = {v["key"] for v in active}
        self.assertEqual(keys, set(hygiene.FORBIDDEN))
        self.assertEqual(hygiene.scan_text("docs/PROGRESS.md", bad), [])
        self.assertEqual(hygiene.scan_text("switch/game/src/main.cpp", bad), [])
        self.assertEqual(hygiene.scan_text("tools/hil/test_recovery.py", bad), [])
        # Legal notice may keep the former project name but not the old paths.
        third = hygiene.scan_text(
            "THIRD_PARTY_NOTICES.md", "Modified by SSSVRecomp-NX\n")
        self.assertEqual(third, [])
        self.assertTrue(hygiene.scan_text(
            "THIRD_PARTY_NOTICES.md", "/switch/sssvnx-game\n"))


if __name__ == "__main__":
    unittest.main()
