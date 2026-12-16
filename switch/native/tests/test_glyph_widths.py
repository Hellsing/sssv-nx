"""Contract tests for the staged Comic Sans glyph-width table (D_80154370).

The title's PRESS START message uses D_80154370 as the per-glyph advance table.
The pinned decomp carries the 400-byte interval as asm/data/2FA70.data.s
(ROM 0x2FA70..0x2FC00, u8[400]); the original native stub fills it with 0x00,
which collapses every glyph to x=160 and makes PRESS START an overlapping blob.
These tests pin the generator, deterministic bytes, fail-closed parsing and the
build wiring that replaces the zero stub without committing ROM-derived data.
"""

from __future__ import annotations

import hashlib
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
GENERATOR = TOOLS / "gen_glyph_widths.py"
PIN_SSSV = REPO.parent / "sssv-native" / "sssv"
PIN_ASM = PIN_SSSV / "asm" / "data" / "2FA70.data.s"
ROM = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"

EXPECTED_SHA256 = "3C2F3528604B67FBA12BB72A1ECD3BC72182C3979167F0CF611A6CD2199E2C46"


def make_asm(words: list[int], label: str = "D_80154370") -> str:
    """Synthetic Splat-style asm fixture (no ROM bytes)."""
    lines = [
        '.include "macro.inc"',
        "",
        '.section .data, "wa"',
        "",
        "nonmatching " + label,
        "",
        "dlabel " + label,
    ]
    for index, word in enumerate(words):
        offset = 0x2FA70 + index * 4
        vram = 0x80154370 + index * 4
        lines.append(
            f"    /* {offset:05X} {vram:08X} {word:08X} */ .word 0x{word:08X}")
    lines.append("enddlabel " + label)
    lines.append("")
    return "\n".join(lines)


def parse_emitted_bytes(text: str) -> bytes:
    match = re.search(r"uint8_t\s+D_80154370\s*\[\s*400\s*\]\s*=\s*\{(.*?)\};",
                      text, re.S)
    if not match:
        raise AssertionError("missing uint8_t D_80154370[400] definition")
    values = re.findall(r"0x([0-9A-Fa-f]{2})", match.group(1))
    if len(values) != 400:
        raise AssertionError(f"expected 400 initializer bytes, got {len(values)}")
    return bytes(int(value, 16) for value in values)


class GlyphWidthTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.generator_exists = GENERATOR.is_file()

    def _require_generator(self):
        self.assertTrue(self.generator_exists,
                        "switch/native/tools/gen_glyph_widths.py must exist")

    def _run_generator(self, asm_path: Path, out_path: Path,
                       extra: list[str] | None = None):
        argv = [sys.executable, str(GENERATOR), "--asm", str(asm_path),
                "--out", str(out_path)]
        if extra:
            argv.extend(extra)
        return subprocess.run(argv, cwd=REPO, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True)

    def test_generator_exists(self):
        self._require_generator()

    def test_pinned_asm_emits_exact_verified_table(self):
        self._require_generator()
        self.assertTrue(PIN_ASM.is_file(), f"missing pinned asm {PIN_ASM}")
        with tempfile.TemporaryDirectory() as tmp:
            out_path = Path(tmp) / "sssvnx_glyph_widths.c"
            proc = self._run_generator(PIN_ASM, out_path)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            data = parse_emitted_bytes(out_path.read_text(encoding="utf-8"))
        self.assertEqual(len(data), 400)
        self.assertEqual(hashlib.sha256(data).hexdigest().upper(),
                         EXPECTED_SHA256)
        self.assertTrue(all(b != 0 for b in data),
                        "the ROM width table has no zero bytes")
        if ROM.is_file():
            rom = ROM.read_bytes()
            self.assertEqual(data, rom[0x2FA70:0x2FC00])

    def test_optional_rom_slice_verification(self):
        self._require_generator()
        if not ROM.is_file():
            self.skipTest("local verified ROM not present")
        with tempfile.TemporaryDirectory() as tmp:
            out_path = Path(tmp) / "sssvnx_glyph_widths.c"
            proc = self._run_generator(PIN_ASM, out_path,
                                       ["--rom", str(ROM)])
            self.assertEqual(proc.returncode, 0, proc.stderr)
            data = parse_emitted_bytes(out_path.read_text(encoding="utf-8"))
        self.assertEqual(hashlib.sha256(data).hexdigest().upper(),
                         EXPECTED_SHA256)

    def test_synthetic_fixture_and_fail_closed_mutations(self):
        self._require_generator()
        valid_words = [0x10101010] * 100
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            asm_path = root / "synthetic.data.s"
            out_path = root / "out.c"
            asm_path.write_text(make_asm(valid_words), encoding="utf-8",
                                newline="\n")
            proc = self._run_generator(asm_path, out_path)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            data = parse_emitted_bytes(out_path.read_text(encoding="utf-8"))
            self.assertEqual(data, bytes([0x10]) * 400)

            bad_cases = {
                "short": make_asm(valid_words[:99]),
                "long": make_asm(valid_words + [0x10101010]),
                "wrong_label": make_asm(valid_words, label="D_80154371"),
                "wrong_offset": make_asm(valid_words).replace(
                    "/* 2FA74 80154374", "/* 2FA78 80154374"),
                "wrong_vram": make_asm(valid_words).replace(
                    "/* 2FA74 80154374", "/* 2FA74 80154378"),
                "bad_comment_value": make_asm(valid_words).replace(
                    "10101010 */ .word 0x10101010",
                    "10101011 */ .word 0x10101010", 1),
                "overflow_word": make_asm(valid_words).replace(
                    "10101010 */ .word 0x10101010",
                    "10101010 */ .word 0x101010100", 1),
                "missing_end": make_asm(valid_words).replace(
                    "enddlabel D_80154370\n", ""),
                "second_label": make_asm(valid_words).replace(
                    "enddlabel D_80154370",
                    "enddlabel D_80154370\ndlabel D_80154374\nenddlabel D_80154374"),
            }
            for name, text in bad_cases.items():
                with self.subTest(name=name):
                    bad_asm = root / f"{name}.s"
                    bad_out = root / f"{name}.c"
                    bad_asm.write_text(text, encoding="utf-8", newline="\n")
                    proc = self._run_generator(bad_asm, bad_out)
                    self.assertNotEqual(proc.returncode, 0,
                                        "generator accepted malformed asm")
                    self.assertFalse(bad_out.exists(),
                                     "failed generator wrote an output file")

    def test_bad_rom_slice_is_rejected(self):
        self._require_generator()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            asm = root / "synthetic.data.s"
            asm.write_text(make_asm([0x10101010] * 100), encoding="utf-8",
                           newline="\n")
            out = root / "out.c"
            rom = root / "bad.z64"
            rom.write_bytes(b"\x00" * (0x2FC00 + 16))
            proc = self._run_generator(asm, out, ["--rom", str(rom)])
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("differ", proc.stderr)
            self.assertFalse(out.exists())
            truncated = root / "truncated.z64"
            truncated.write_bytes(b"\x00" * 0x100)
            proc = self._run_generator(asm, out, ["--rom", str(truncated)])
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("truncated", proc.stderr)
            self.assertFalse(out.exists())

    def test_zero_stub_removed_and_build_wires_generated_source(self):
        extra = (REPO / "switch" / "native" / "src" /
                 "libultra_native_extra.c").read_text(encoding="utf-8")
        self.assertNotIn("u8 D_80154370", extra)
        self.assertNotIn("D_80154370[0x100]", extra)
        stage = (TOOLS / "stage_game_sources.py").read_text(encoding="utf-8")
        self.assertIn("gen_glyph_widths.py", stage)
        self.assertIn("2FA70.data.s", stage)
        self.assertIn("sssvnx_glyph_widths.c", stage)
        cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8")
        self.assertIn("sssvnx_glyph_widths.c", cmake)
        self.assertIn("asm/data/2FA70.data.s", cmake)
        self.assertIn("gen_glyph_widths.py", cmake)


if __name__ == "__main__":
    unittest.main()
