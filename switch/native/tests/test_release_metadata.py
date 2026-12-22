"""Release identity, embedded notices and packaged-metadata contracts."""
from __future__ import annotations

import pathlib
import sys
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(TESTS))
import gen_embedded_notices  # noqa: E402
import pin_reader  # noqa: E402


class ReleaseMetadataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8")
        cls.build_ps1 = (REPO / "switch" / "native" / "tools" /
                         "build_native.ps1").read_text(encoding="utf-8")
        cls.gui = (SRC / "sssv_gui.cpp").read_text(encoding="utf-8")
        cls.notices = (REPO / "THIRD_PARTY_NOTICES.txt").read_text(encoding="utf-8")

    def test_release_version_is_narrow_and_preserves_diagnostic_identities(self):
        self.assertIn('set(SSSVNX_NATIVE_RELEASE_VERSION "" CACHE STRING', self.cmake)
        self.assertIn('SSSVNX_NATIVE_RELEASE_VERSION must match [A-Za-z0-9._-]{1,15}',
                      self.cmake)
        self.assertIn("cannot be combined with diagnostic NACP identities", self.cmake)
        self.assertIn("SSSVNX_NATIVE_RELEASE_VERSION requires SSSVNX_NATIVE_LINK_GAME=ON",
                      self.cmake)
        # Diagnostic defaults stay unchanged when no release version is set.
        for version in ("0.1.0-m04a-bootdiag", "0.1.0-m04a-diag", "0.1.0-m04a"):
            self.assertIn(f'set(SSSVNX_NATIVE_NACP_VERSION "{version}")', self.cmake)
        self.assertIn('set(SSSVNX_NATIVE_NACP_TITLE "sssv-nx")', self.cmake)
        self.assertIn('set(SSSVNX_NATIVE_NACP_AUTHOR "Hellsing")', self.cmake)
        self.assertIn('SSSVNX_DISPLAY_VERSION="${SSSVNX_NATIVE_NACP_VERSION}"',
                      self.cmake)
        self.assertIn("-ffile-prefix-map=", self.cmake)
        self.assertIn('_sssvnx_prefix_map("${CMAKE_BINARY_DIR}" "build")',
                      self.cmake)
        self.assertIn('_sssvnx_prefix_map("${SSSVNX_SSSV_SRC}" "mkst-sssv")',
                      self.cmake)
        self.assertIn(
            '_sssvnx_prefix_map("${SSSVNX_LIBULTRASHIP_SRC}" "libultraship-nx")',
            self.cmake)
        for cap_check in ("NACP title must be 1..511 bytes",
                          "NACP author must be 1..255 bytes",
                          "NACP display version must be 1..15 bytes"):
            self.assertIn(cap_check, self.cmake)
        self.assertIn("[string]$ReleaseVersion = ''", self.build_ps1)
        self.assertIn("ReleaseVersion must match [A-Za-z0-9._-]{1,15}",
                      self.build_ps1)
        self.assertIn("ReleaseVersion cannot be combined with Diagnostic", self.build_ps1)
        self.assertIn("-DSSSVNX_NATIVE_RELEASE_VERSION=$ReleaseVersion",
                      self.build_ps1)

    def test_about_shows_build_version_and_embedded_notices(self):
        self.assertIn('#include "sssv_embedded_notices.h"', self.gui)
        self.assertIn('draw_text_wrapped("Build: %s", SSSVNX_BUILD_ID);', self.gui)
        self.assertIn('draw_text_wrapped("Version: %s", SSSVNX_DISPLAY_VERSION);',
                      self.gui)
        self.assertIn("THIRD-PARTY NOTICES - page %d / %d", self.gui)
        self.assertIn("ImGui::TextUnformatted(pages[(size_t)page].begin",
                      self.gui)
        # The misleading right-stick camera string is gone from the UI.
        self.assertNotIn("Right stick: camera", self.gui)
        self.assertNotIn("Free Look", self.gui)

    def test_notices_are_synced_and_include_required_license_texts(self):
        expected = gen_embedded_notices.render(self.notices)
        actual = (SRC / "sssv_embedded_notices.h").read_text(encoding="utf-8")
        self.assertEqual(actual, expected)
        self.assertIn("THIRD_PARTY_NOTICES", self.notices)
        sssv_pin = pin_reader.sssv_pin()
        lus_pin = pin_reader.lus_pin()
        self.assertRegex(sssv_pin, r"^[0-9a-f]{40}$")
        self.assertRegex(lus_pin, r"^[0-9a-f]{40}$")
        # Current notices and the embedded copy must name the actual pins.
        for text in (self.notices, actual):
            self.assertIn(f"mkst/sssv decompilation (commit {sssv_pin})", text)
            self.assertIn(f"Hellsing/libultraship-nx @ {lus_pin}", text)
            self.assertIn(f"Game source mkst/sssv @ {sssv_pin}", text)
            self.assertNotIn("2a51ff684623632a15e9282d8e977eb4584fee41", text)
            self.assertNotIn("43bca98634e93f7f4ef7eddec4be12f70d74f0a2", text)
        self.assertIn("audio_task.c", self.notices)
        self.assertIn("mkst/sssv", self.notices)
        self.assertIn("SSSV_Recomp", self.notices)
        self.assertIn("GCC Runtime Library Exception 3.1", self.notices)
        self.assertIn("Mozilla Public License 2.0", self.notices)
        self.assertIn("156 libsssvnx_game.a members are linked", self.notices)
        self.assertIn("144 staged game-source objects", self.notices)
        self.assertIn("12 generated sssvnx_* runtime/data", self.notices)
        self.assertIn("behaviours.c", self.notices)
        self.assertIn("PR #170", self.notices)
        # Embedded notice text must not trip the audio-provenance binary token
        # scan with a bare proprietary filename; only the project-owned
        # audio_al_* names may carry the token.
        self.assertNotIn("csplayer.c",
                         self.notices.replace("audio_al_csplayer.c", ""))
        # The complete pinned libultraship MIT text is present both in the
        # standalone license file and in the notices, independent of whether
        # the optional sibling out-of-tree checkout exists.
        lic = REPO / "LICENSES" / "libultraship-nx-MIT.txt"
        self.assertTrue(lic.is_file(), "LICENSES/libultraship-nx-MIT.txt missing")
        lic_text = lic.read_text(encoding="utf-8").replace("\r\n", "\n").strip()
        self.assertIn(lic_text, self.notices)
        lus_license = (REPO.parent / "sssv-native" / "libultraship-nx-fork" /
                       "LICENSE")
        if lus_license.is_file():
            text = lus_license.read_text(encoding="utf-8").replace("\r\n", "\n").strip()
            self.assertIn(text, self.notices)
            self.assertEqual(lic_text, text)
        fast_license = (REPO.parent / "sssv-native" / "libultraship-nx-fork" /
                        "src" / "fast" / "LICENSE.txt")
        if fast_license.is_file():
            text = fast_license.read_text(encoding="utf-8").replace("\r\n", "\n").strip()
            self.assertIn(text, self.notices)
        self.assertIn("Copyright (c) 2022 kenix3 kenixwhisperwind@gmail.com",
                      self.notices)

    def test_public_v110_readme_and_owner_clearance_contract(self):
        readme = (REPO / "README.md").read_text(encoding="utf-8")
        self.assertIn('<h1 align="center">', readme)
        self.assertIn(
            '<img src="assets/logo/sssv-nx-banner.jpg" width="100%" '
            'alt="Space Station Silicon Valley">', readme)
        self.assertIn("## Installation", readme)
        self.assertIn(
            "[![Listed on PlayPorted](https://playported.com/badge.svg)]"
            "(https://playported.com/ports/4133-space-station-silicon-valley/)",
            readme)
        for target in (
            "https://github.com/Hellsing/sssv-nx/releases/download/v1.1.0/"
            "sssv-nx-1.1.0.zip",
            "https://github.com/Hellsing/sssv-nx/releases/download/v1.1.0/"
            "sssv-nx.nro",
            "https://github.com/Hellsing/sssv-nx/releases/tag/v1.1.0",
            "https://github.com/Hellsing/sssv-nx/releases/download/v1.1.0/"
            "SHA256SUMS",
        ):
            self.assertIn(target, readme)
        for rel in (
            "assets/logo/sssv-nx-banner.jpg",
            "docs/BUILDING.md",
            "THIRD_PARTY_NOTICES.txt",
            "docs/licensing/position.md",
            "docs/m04a/hd-textures.md#pack-conversion-and-limits",
        ):
            self.assertTrue((REPO / rel.split("#", 1)[0]).is_file(), rel)
            self.assertIn(rel, readme)
        self.assertNotIn("source-only", readme.lower())
        self.assertNotIn("v0.1.0-preview.1", readme)
        self.assertNotIn("releases/download/v1.0.0/", readme)
        self.assertNotIn("releases/tag/v1.0.0", readme)
        self.assertNotIn("releases/download/v1.0.1/", readme)
        self.assertNotIn("releases/tag/v1.0.1", readme)
        self.assertNotIn("development builds only", readme)
        self.assertNotIn("v1.0.1 does not support HD packs", readme)
        for required in (
            "## What's new in v1.1.0",
            "**Widescreen gameplay**",
            "**Optional HD textures and fonts**",
            "**New Mods menu**",
            "**Fast-forward**",
            "| 48,497 | 17,841,055,937 | $133.01 |",
            "$2.74 per 1,000 API requests",
            "Between 22 November and 21 December 2026",
            "100% on DeepSeek",
            "## Controls",
            "## Updating",
            "## How I built the port",
            "## Credits",
            "Title screen buttons | +, A or B",
            "Skip startup sequences | + or A",
            "Animal detail distance | Extended",
            "Fast forward | 2x",
            "Fast forward activation | Toggle",
            "Fast forward shortcut | Minus",
            "HD world textures | On",
            "HD HUD, menu & title | On",
            "HD text | On",
            "Normal gameplay starts at **1x**",
            "Press **Minus** to activate **2x**",
            "game audio is temporarily muted",
            "existing valid user settings are preserved",
            "HD artwork is optional and is **not included**",
            "it does not replace every original texture",
            "third-party/user-supplied material",
            "only convert and use packs you have the right to use",
            "behind-eye fog handling",
            "does not include the original ROM or any extracted asset archive",
            "The **Minus + ZR** application-exit chord does not enable fast-forward",
            "Saves and valid settings carry over from v1.0.0 and v1.0.1",
            "version and build ID from **R3 → About**",
            "Minus | Toggle fast-forward (default)",
            "Hold - and ZR together | Exit the game",
        ):
            self.assertIn(required, readme)
        self.assertNotIn("Fixed camera-dependent blue terrain rendering", readme)
        self.assertNotIn("fixes camera-dependent blue terrain rendering", readme)
        # Fresh-install defaults documented in the README must match the
        # shared implementation defaults.
        mods_header = (REPO / "switch" / "native" / "compat" /
                       "sssvnx_mods.h").read_text(encoding="utf-8")
        for value in (
            "#define SSSV_MODS_DEFAULT_TITLE_BUTTONS SSSV_MODS_TITLE_PLUS_A_B",
            "#define SSSV_MODS_DEFAULT_SKIP_STARTUP SSSV_MODS_SKIP_PLUS_A",
            "#define SSSV_MODS_DEFAULT_ANIMAL_DETAIL SSSV_MODS_DETAIL_EXTENDED",
            "#define SSSV_MODS_DEFAULT_FAST_FORWARD_RATE SSSV_MODS_FF_2X",
            "#define SSSV_MODS_DEFAULT_FAST_FORWARD_MODE SSSV_MODS_FF_MODE_TOGGLE",
            "#define SSSV_MODS_DEFAULT_FAST_FORWARD_BINDING SSSV_MODS_FF_BIND_MINUS",
            "#define SSSV_MODS_DEFAULT_HD SSSV_MODS_HD_ON",
        ):
            self.assertIn(value, mods_header)
        # Authentic Audio/Graphics captures remain included and accurate.
        for rel in (
            "assets/screenshots/sssv-nx-menu-audio.jpg",
            "assets/screenshots/sssv-nx-menu-graphics.jpg",
            "assets/logo/sssv-nx-icon.jpg",
        ):
            self.assertTrue((REPO / rel).is_file(), rel)
            if rel.startswith("assets/screenshots/"):
                self.assertIn(rel, readme)
        notices_norm = " ".join(self.notices.split())
        self.assertIn("Owner-confirmed clearance.", notices_norm)
        self.assertIn("clearance records, not a license grant or legal advice",
                      notices_norm)
        self.assertIn("On 2026-12-21", notices_norm)
        self.assertIn(
            "same native distribution scope for the sssv-nx v1.0.1 release",
            notices_norm)
        self.assertIn("On 2026-12-22", notices_norm)
        self.assertIn(
            "same native distribution scope for the sssv-nx v1.1.0 release",
            notices_norm)
        self.assertIn(
            "recorded hardware acceptance of the enhanced HD texture", notices_norm)
        self.assertIn("supplied by the project maintainer", notices_norm)
        for stale in (
            "No SGI permission is on",
            "Distribution review remains required",
            "No license or permission from those rights holders",
            "Owner-confirmed clearance for the public v1.0.0 release",
        ):
            self.assertNotIn(stale, self.notices)
        position = (REPO / "docs" / "licensing" / "position.md").read_text(
            encoding="utf-8")
        self.assertIn(
            "## 11. Owner-confirmed clearance for the public v1.0.0 release "
            "(2026-12-20)", position)
        self.assertIn(
            "## 12. Owner-authorized v1.0.1 patch release (2026-12-21)",
            position)
        self.assertIn(
            "## 13. Owner-authorized v1.1.0 release (2026-12-22)", position)
        self.assertIn("Release outcome (2026-12-20)", position)
        self.assertIn("Release outcome (2026-12-21)", position)
        self.assertIn("owner-provided hardware acceptance", position)
        self.assertIn("maintainer supplied two project", position)
        self.assertIn(f"`{pin_reader.sssv_pin()}`", position)
        self.assertIn(f"`{pin_reader.lus_pin()}`", position)
        # Historical v1.0.1/preview pin records stay preserved.
        self.assertIn("`1ed404c386dba09450502b96b631643e343b09e3`", position)
        self.assertIn("43bca98634e93f7f4ef7eddec4be12f70d74f0a2", position)
        building = (REPO / "docs" / "BUILDING.md").read_text(encoding="utf-8")
        for value in (
            "out/native/release-1.1.0",
            "out/native/staged/release-1.1.0",
            "out/native/release-1.1.0/sssvnx-native.map",
            "sssv-nx-1.1.0",
            "-ReleaseVersion 1.1.0",
            "sssv-nx-1.1.0.zip",
            "releases/tag/v1.1.0",
            "LINK_DEPENDS",
        ):
            self.assertIn(value, building)
        self.assertNotIn("out/native/release-1.1.0/native/sssvnx-native.map",
                         building)
        agents = (REPO / "AGENTS.md").read_text(encoding="utf-8")
        self.assertIn("scoped native binary releases", agents)
        self.assertIn("2026-12-22", agents)
        self.assertIn("v1.1.0", agents)
        self.assertIn("Forbidden in Git and in any release or distribution", agents)
        self.assertNotIn("Public source, no shipping", agents)
        self.assertNotIn("special session-handoff workflow", agents)
        third_md = (REPO / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")
        self.assertIn("historical notice record", third_md)
        self.assertIn("v1.0.1", third_md)
        self.assertIn("v1.1.0", third_md)
        # Retired artwork names/claims must not describe the current build.
        self.assertNotIn("sssv-nx-logo.svg", readme)
        self.assertNotIn("sssv-nx-logo.png", readme)
        self.assertNotIn("two-chevron", building)
        self.assertNotIn("sssv-nx-logo.svg", building)
        self.assertNotIn("sssv-nx-logo.png", building)

    def test_audio_time_boundary_helper_contract(self):
        csplayer = (SRC / "audio_al_csplayer.c").read_text(encoding="utf-8")
        internal = (SRC / "audio_al_internal.h").read_text(encoding="utf-8")
        self.assertIn("sssv_al_time_from_u64", internal)
        self.assertIn("sssv_al_time_from_u64(ext->current_us)", csplayer)
        test = (TESTS / "audio_al_csplayer_host_test.c").read_text(
            encoding="utf-8")
        self.assertIn("test_time_boundary_saturation", test)
        self.assertIn("time boundary seconds", test)


if __name__ == "__main__":
    unittest.main()
