"""Regression for the intro trademark fade lookup on the native layout.

The pinned overlay1 code computes:

    spC7 = 0xFF - gAsinDegreesQ8Table[D_80299E08_63D4A8 + 233];

On the N64 US 1.0 data layout the symbol addresses in symbol_addrs.us.txt are:

    gAsinDegreesQ8Table  0x80152040 size 0x208 (260 s16 entries)
    D_80152248           0x80152248 size 0x108 (264 bytes)
    gSineTable           0x80152350 size 0x438

so index (counter + 233) is byte offset 2*(counter + 233) from gAsin, which is
gSineTable[counter - 159]. For counter=161..244 this reads gSineTable[2..85] and
yields a monotonic 247..0 RGB intensity fade; the first zero at counter 244 sets
D_80299E08 to 260 inside the same frame. Counters 245..248 are never reached.
The native AArch64 link does not preserve that adjacency: the out-of-bounds read
lands in sAtanDegreesQ8Table float bytes and wraps to alternating intensities.
This is the owner-reported trademark flicker. The staged source must use the
original gSineTable entry explicitly without changing the counter, duration,
alpha, or transition conditions.
"""

from __future__ import annotations

import importlib.util
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = "1ed404c386dba09450502b96b631643e343b09e3"

OLD_LOOKUP = (
    "                        spC7 = 0xFF - "
    "gAsinDegreesQ8Table[D_80299E08_63D4A8 + 233];"
)
NEW_LOOKUP = (
    "                        /* sssv-nx session 42: the free N64 layout places\n"
    "                           gAsinDegreesQ8Table (0x208) + D_80152248 (0x108)\n"
    "                           before gSineTable, so index counter + 233 resolves\n"
    "                           to gSineTable[counter - 159]. The native layout is\n"
    "                           not contiguous; use the original source table\n"
    "                           entry explicitly without changing the fade. */\n"
    "                        spC7 = 0xFF - gSineTable[D_80299E08_63D4A8 - 159];"
)
SAMPLE_COUNTERS = (10, 11, 160, 161, 170, 180, 200, 220, 240, 243, 244, 248, 249)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_fade_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def parse_symbol_addrs(path: Path) -> dict[str, tuple[int, int]]:
    result: dict[str, tuple[int, int]] = {}
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        match = re.match(
            r"^(\w+)\s*=\s*(0x[0-9A-Fa-f]+);.*\bsize:(0x[0-9A-Fa-f]+)", line)
        if match:
            result[match.group(1)] = (int(match.group(2), 16),
                                      int(match.group(3), 16))
    return result


def parse_sine_table(path: Path) -> list[int]:
    text = path.read_text(encoding="utf-8", errors="replace")
    match = re.search(
        r"s16\s+gSineTable\[1170\]\s*=\s*\{(?P<body>.*?)\};",
        text, re.DOTALL)
    if not match:
        raise ValueError("gSineTable[1170] definition missing from mtx.h")
    return [int(value) for value in re.findall(r"-?\d+", match.group("body"))]


class IntroTrademarkFadeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        cls.overlay = PIN / "src.us" / "overlay1_6384F0.c"
        cls.pinned_overlay = (cls.overlay.read_text(encoding="utf-8",
                                                    errors="replace")
                              if cls.overlay.is_file() else None)
        cls.addrs = parse_symbol_addrs(PIN / "symbol_addrs.us.txt")
        cls.sine = parse_sine_table(PIN / "src.us" / "core" / "mtx.h")

    def expected_intensity(self, counter: int) -> int | None:
        # render_title_screen_frame case 0 draws only for 11..248 inclusive.
        if not 11 <= counter <= 248:
            return None
        if counter <= 160:
            return 0xFF
        return 0xFF - self.sine[counter - 159]

    def test_original_layout_derives_sine_table_lookup(self):
        asin_addr, asin_size = self.addrs["gAsinDegreesQ8Table"]
        mapping_addr, mapping_size = self.addrs["D_80152248"]
        sine_addr, _ = self.addrs["gSineTable"]
        self.assertEqual(asin_size, 0x208)
        self.assertEqual(mapping_size, 0x108)
        self.assertEqual(mapping_addr, asin_addr + asin_size)
        self.assertEqual(sine_addr, mapping_addr + mapping_size)
        # Index in the pinned expression -> gSineTable index.
        delta_entries = (sine_addr - asin_addr) // 2
        self.assertEqual(delta_entries, 392)
        self.assertEqual(392 + (161 - 159), 161 + 233)
        self.assertEqual(392 + (248 - 159), 248 + 233)
        # The index is beyond the declared 260-entry table on the host.
        self.assertGreaterEqual(161 + 233, asin_size // 2)

    def test_expected_curve_is_monotonic_and_ends_at_black(self):
        samples = {
            counter: self.expected_intensity(counter)
            for counter in SAMPLE_COUNTERS
        }
        self.assertIsNone(samples[10])
        self.assertEqual(samples[11], 255)
        self.assertEqual(samples[160], 255)
        self.assertEqual(samples[161], 247)
        self.assertEqual(samples[243], 1)
        self.assertEqual(samples[244], 0)
        self.assertEqual(samples[248], 0)
        self.assertIsNone(samples[249])
        values = [self.expected_intensity(c) for c in range(161, 245)]
        self.assertEqual(values[0], 247)
        self.assertEqual(values[-1], 0)
        for a, b in zip(values, values[1:]):
            self.assertGreaterEqual(b, 0)
            self.assertLessEqual(b, a, "fade intensity must not increase")
        self.assertGreater(len(set(values)), 60,
                           "expected a gradual multi-step fade")
        self.assertEqual(values.index(0) + 161, 244,
                         "source sets counter 260 on the first zero at 244")

    def test_pinned_source_has_exact_unfixed_anchor(self):
        if self.pinned_overlay is None:
            self.skipTest("pinned checkout not present")
        self.assertEqual(self.pinned_overlay.count(OLD_LOOKUP), 1)
        self.assertNotIn(NEW_LOOKUP, self.pinned_overlay)

    def test_transform_is_exact_and_fails_closed(self):
        untouched = (
            "                D_80299E08_63D4A8++;\n"
            "                if ((D_80299E08_63D4A8 > 10) && "
            "(D_80299E08_63D4A8 < 249)) {\n"
            "                    spC7 = 0xFF;\n"
            "                    if (D_80299E08_63D4A8 > 160) {\n"
            + OLD_LOOKUP + "\n"
            "                    }\n"
            "                    if (spC7 == 0) {\n"
            "                        D_80299E08_63D4A8 = 260;\n"
            "                    }\n"
            "                    init_sprite2d_render(&gMainDL, spC7, spC7, "
            "spC7, 0xFF);\n"
            "                }\n"
        )
        blob = "header\n" + untouched + "footer\n"
        staged = self.stager.transform_intro_trademark_fade(blob)
        self.assertIn("spC7 = 0xFF - gSineTable[D_80299E08_63D4A8 - 159];",
                      staged)
        self.assertNotIn(OLD_LOOKUP, staged)
        self.assertEqual(staged.replace(NEW_LOOKUP, OLD_LOOKUP, 1), blob)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_intro_trademark_fade(staged)

    def test_transform_drift_fails_closed(self):
        bad_inputs = [
            "no anchor here\n",
            (OLD_LOOKUP + "\n") * 2,
            OLD_LOOKUP.replace("+ 233", "+ 232"),
            OLD_LOOKUP.replace("0xFF - ", "0xFF + "),
            OLD_LOOKUP + " // drift",
            NEW_LOOKUP + "\n" + OLD_LOOKUP,
        ]
        for bad in bad_inputs:
            with self.subTest(bad=bad[:96]):
                with self.assertRaises((SystemExit, ValueError)):
                    self.stager.transform_intro_trademark_fade(bad)

    def test_stager_wiring_and_staged_tree(self):
        self.assertIn("def transform_intro_trademark_fade(", self.stager_text)
        self.assertIn(
            'patch_staged_text("overlay1_6384F0.c", '
            'transform_intro_trademark_fade)', self.stager_text)
        if not self.overlay.is_file():
            self.skipTest("pinned checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="fade_stage_", dir=tests_dir) as tmp:
            stage = Path(tmp) / "stage"
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "stage_game_sources.py"),
                 "--sssv", str(PIN), "--stage", str(stage),
                 "--pin", PIN_COMMIT, "--repo", str(REPO)],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                encoding="utf-8", errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stdout)
            staged = (stage / "src.us" / "overlay1_6384F0.c").read_text(
                encoding="utf-8")
            self.assertNotIn(OLD_LOOKUP, staged)
            self.assertIn(NEW_LOOKUP, staged)


if __name__ == "__main__":
    unittest.main()
