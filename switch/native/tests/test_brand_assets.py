"""Brand asset and NACP/build identity contract for sssv-nx.

Checks the original logo assets, the deterministic generator, the 256x256 RGB
JPEG icon required by the Switch home menu, and the CMake NACP/icon/NRO wiring.
"""

from __future__ import annotations

import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
ASSETS = REPO / "assets" / "logo"
GENERATOR = REPO / "tools" / "brand" / "make_logo.py"
CMAKELISTS = REPO / "switch" / "native" / "CMakeLists.txt"


def jpeg_info(data: bytes) -> dict:
    if not (data.startswith(b"\xff\xd8") and data.endswith(b"\xff\xd9")):
        raise ValueError("not a complete JPEG stream")
    i = 2
    while i < len(data) - 1:
        if data[i] != 0xFF:
            i += 1
            continue
        marker = data[i + 1]
        i += 2
        if marker in (0xD8, 0xD9) or 0xD0 <= marker <= 0xD7:
            continue
        length = struct.unpack_from(">H", data, i)[0]
        if marker in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7,
                      0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
            precision, height, width, components = struct.unpack_from(">BHHB", data, i + 2)
            return {"width": width, "height": height, "components": components,
                    "precision": precision, "sof": marker}
        i += length
    raise ValueError("JPEG has no SOF marker")


class BrandAssetsTest(unittest.TestCase):
    def test_logo_assets_exist_and_have_expected_formats(self):
        svg = ASSETS / "sssv-nx-logo.svg"
        png = ASSETS / "sssv-nx-logo.png"
        icon = ASSETS / "sssv-nx-icon.jpg"
        for path in (svg, png, icon):
            self.assertTrue(path.is_file(), f"missing asset: {path}")
            self.assertGreater(path.stat().st_size, 0)
        svg_text = svg.read_text(encoding="utf-8")
        self.assertIn("<svg", svg_text)
        self.assertIn("sssv-nx", svg_text)
        self.assertNotIn("nintendo", svg_text.lower())
        png_bytes = png.read_bytes()
        self.assertEqual(png_bytes[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(struct.unpack_from(">II", png_bytes, 16), (1024, 320))
        info = jpeg_info(icon.read_bytes())
        self.assertEqual((info["width"], info["height"]), (256, 256))
        self.assertEqual(info["components"], 3)

    def test_generator_reproduces_valid_assets(self):
        with tempfile.TemporaryDirectory() as folder:
            result = subprocess.run(
                [sys.executable, str(GENERATOR), "--out-dir", folder],
                capture_output=True, text=True, check=False, timeout=60)
            self.assertEqual(result.returncode, 0, result.stderr)
            out = Path(folder)
            for name in ("sssv-nx-logo.svg", "sssv-nx-logo.png",
                         "sssv-nx-icon.jpg"):
                self.assertTrue((out / name).is_file(), name)
            self.assertEqual(
                jpeg_info((out / "sssv-nx-icon.jpg").read_bytes())["width"], 256)
            self.assertEqual((out / "sssv-nx-logo.png").read_bytes()[:8],
                             b"\x89PNG\r\n\x1a\n")

    def test_cmake_sets_identity_author_icon_and_canonical_nro(self):
        cmake = CMAKELISTS.read_text(encoding="utf-8")
        self.assertIn('set(SSSVNX_NATIVE_NACP_TITLE "sssv-nx")', cmake)
        self.assertIn('set(SSSVNX_NATIVE_NACP_AUTHOR "Hellsing")', cmake)
        self.assertIn("sssv-nx-icon.jpg", cmake)
        self.assertIn('--icon=${SSSVNX_NATIVE_ICON}', cmake)
        self.assertIn('"${CMAKE_BINARY_DIR}/sssv-nx.nro"', cmake)
        self.assertNotIn("sssvnx-native.nro", cmake)
        # The old bug passed the short description into the author position.
        nacp = re.search(
            r'COMMAND "\$\{NX_NACPTOOL_EXE\}" --create\s*\n?'
            r'\s*"\$\{SSSVNX_NATIVE_NACP_TITLE\}"\s*\n?'
            r'\s*"\$\{SSSVNX_NATIVE_NACP_AUTHOR\}"\s*\n?'
            r'\s*"\$\{SSSVNX_NATIVE_NACP_VERSION\}"', cmake)
        self.assertIsNotNone(nacp, "nacptool must receive title, author, version")
        self.assertNotIn("SSSVNX_NATIVE_NACP_SHORT", cmake)


if __name__ == "__main__":
    unittest.main()
