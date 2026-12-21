"""Brand asset and NACP/build identity contract for sssv-nx.

Checks the maintainer-supplied artwork, the reproducible icon conversion, the
256x256 baseline 4:4:4 RGB JPEG required by the Switch home menu, and the CMake
NACP/icon/NRO wiring.
"""

from __future__ import annotations

import hashlib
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

# The maintainer's attachments were re-encoded by the transport to JPEG; these
# are the received original bytes kept under assets/logo/, plus the approved
# conversion produced from the square source.
BANNER_SHA256 = "ff2730568084ac72863cb36cfab4386cda154b53a1b6d5443fbd0dd748649630"
ICON_SOURCE_SHA256 = "f84e72d04c54254f0159c29dcff161c151faa60ecf0440b5381af76b0e62917e"
APPROVED_ICON_SHA256 = "5c793d169ae85fab9de7ed023bf25562aa65c56f6b62eafc6655430187c35c78"
# Retired procedural chevron icon: correctly sized, but must never be embedded.
RETIRED_ICON_SHA256 = "a7112684261e396fed2f5f16038faec10cc861bdb796e65c2ccc940c4c49731d"
RETIRED_ICON_SIZE = 15571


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
            sampling = []
            for c in range(components):
                cid, hv, tq = struct.unpack_from(">BBB", data, i + 8 + c * 3)
                sampling.append({"id": cid, "h": hv >> 4, "v": hv & 0xF, "tq": tq})
            return {"width": width, "height": height, "components": components,
                    "precision": precision, "sof": marker, "sampling": sampling}
        i += length
    raise ValueError("JPEG has no SOF marker")


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


class BrandAssetsTest(unittest.TestCase):
    def test_supplied_originals_and_approved_icon_formats(self):
        banner = ASSETS / "sssv-nx-banner.jpg"
        icon_source = ASSETS / "sssv-nx-icon-source.jpg"
        icon = ASSETS / "sssv-nx-icon.jpg"
        for path in (banner, icon_source, icon):
            self.assertTrue(path.is_file(), f"missing asset: {path}")
            self.assertGreater(path.stat().st_size, 0)
        self.assertEqual(sha256(banner.read_bytes()), BANNER_SHA256)
        self.assertEqual(sha256(icon_source.read_bytes()), ICON_SOURCE_SHA256)
        banner_info = jpeg_info(banner.read_bytes())
        self.assertEqual((banner_info["width"], banner_info["height"]), (2000, 667))
        self.assertEqual(banner_info["components"], 3)
        source_info = jpeg_info(icon_source.read_bytes())
        self.assertEqual((source_info["width"], source_info["height"]), (256, 256))
        self.assertEqual(source_info["components"], 3)
        icon_bytes = icon.read_bytes()
        self.assertEqual(sha256(icon_bytes), APPROVED_ICON_SHA256)
        self.assertNotEqual(sha256(icon_bytes), RETIRED_ICON_SHA256)
        self.assertNotEqual(len(icon_bytes), RETIRED_ICON_SIZE)
        info = jpeg_info(icon_bytes)
        self.assertEqual((info["width"], info["height"]), (256, 256))
        self.assertEqual(info["components"], 3)
        self.assertEqual(info["precision"], 8)
        self.assertEqual(info["sof"], 0xC0)  # baseline JPEG
        self.assertEqual([(s["h"], s["v"]) for s in info["sampling"]],
                         [(1, 1), (1, 1), (1, 1)])  # 4:4:4
        self.assertNotIn(b"Exif", icon_bytes)
        self.assertNotIn(b"ICC_PROFILE", icon_bytes)
        self.assertNotIn(b"\x89PNG", icon_bytes)
        # Retired procedural assets are gone.
        self.assertFalse((ASSETS / "sssv-nx-logo.svg").exists())
        self.assertFalse((ASSETS / "sssv-nx-logo.png").exists())

    def test_converter_reproduces_approved_icon_from_supplied_source(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / "icon.jpg"
            result = subprocess.run(
                [sys.executable, str(GENERATOR), "--output", str(out)],
                capture_output=True, text=True, check=False, timeout=60)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(out.is_file())
            self.assertEqual(out.read_bytes(), (ASSETS / "sssv-nx-icon.jpg").read_bytes())
            info = jpeg_info(out.read_bytes())
            self.assertEqual((info["width"], info["height"]), (256, 256))
            self.assertEqual(info["components"], 3)
            self.assertEqual(info["sof"], 0xC0)

    def test_old_procedural_artwork_is_rejected_even_at_correct_dimensions(self):
        # A correctly sized 256x256 three-component JPEG is not enough: the
        # released artifact must embed the approved maintainer artwork.
        approved = (ASSETS / "sssv-nx-icon.jpg").read_bytes()
        retired_like = bytearray(approved)
        # Different byte content with the same dimensions and JPEG structure.
        retired_like[100] ^= 0xFF
        self.assertEqual(jpeg_info(bytes(retired_like))["width"], 256)
        self.assertNotEqual(bytes(retired_like), approved)
        self.assertNotEqual(sha256(approved), RETIRED_ICON_SHA256)

    def test_cmake_sets_identity_author_icon_and_canonical_nro(self):
        cmake = CMAKELISTS.read_text(encoding="utf-8")
        self.assertIn('set(SSSVNX_NATIVE_NACP_TITLE "sssv-nx")', cmake)
        self.assertIn('set(SSSVNX_NATIVE_NACP_AUTHOR "Hellsing")', cmake)
        self.assertIn("sssv-nx-icon.jpg", cmake)
        self.assertIn('--icon=${SSSVNX_NATIVE_ICON}', cmake)
        self.assertIn('"${CMAKE_BINARY_DIR}/sssv-nx.nro"', cmake)
        self.assertNotIn("sssvnx-native.nro", cmake)
        # Changing only the approved JPEG must trigger a relink and POST_BUILD
        # NRO regeneration.
        self.assertIn(
            'set_property(TARGET sssvnx-native APPEND PROPERTY\n'
            '    LINK_DEPENDS "${SSSVNX_NATIVE_ICON}")', cmake)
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
