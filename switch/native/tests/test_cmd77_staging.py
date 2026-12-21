"""Tests for the little-endian CmdType77 staging transform.

The pinned mkst/sssv header declares CmdType77 byte6/byte7 bitfields in
big-endian IDO order. On little-endian AArch64 GCC/Clang the first declared
field occupies the low bits, so the staged copy reverses each one-byte
declaration list while preserving size, alignment, offsets and raw wire bytes.
No ROM or console data is used.
"""

from __future__ import annotations

import importlib.util
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
ABI = REPO / "switch" / "native" / "src" / "abi_game_contract.c"
DEVKIT_GCC = Path(r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-gcc.exe")
DEVKIT_OBJCOPY = Path(r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-objcopy.exe")
DEVKIT_OBJDUMP = Path(r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-objdump.exe")

OLD_CMD77 = (
    "typedef struct {\n"
    "  /* 0x0 */ u8 unk0;  // lbu a0,4(s0)\n"
    "  /* 0x1 */ u8 unk1;  // lbu a1,5(s0)\n"
    "  /* 0x2 */ u8 unk2;  // lbu a2,6(s0)\n"
    "  /* 0x3 */ u8 unk3;  // lbu a3,7(s0)\n"
    "  /* 0x4 */ u8 unk4;  // 8, 9\n"
    "  /* 0x5 */ u8 unk5;\n"
    "  /* 0x6 */ struct {\n"
    "                s8  unk0 : 5;\n"
    "                u8  unk5 : 1;\n"
    "                u8  unk6 : 1;\n"
    "                u8  pad7 : 1;\n"
    "            } unk6;\n"
    "  /* 0x7 */ struct {\n"
    "                u8  unk0 : 5;\n"
    "                u8  unk5 : 3;\n"
    "            } unk7;\n"
    "} CmdType77;"
)
NEW_CMD77 = (
    "typedef struct {\n"
    "  /* 0x0 */ u8 unk0;  // lbu a0,4(s0)\n"
    "  /* 0x1 */ u8 unk1;  // lbu a1,5(s0)\n"
    "  /* 0x2 */ u8 unk2;  // lbu a2,6(s0)\n"
    "  /* 0x3 */ u8 unk3;  // lbu a3,7(s0)\n"
    "  /* 0x4 */ u8 unk4;  // 8, 9\n"
    "  /* 0x5 */ u8 unk5;\n"
    "  /* 0x6 */ struct {\n"
    "                u8  pad7 : 1;\n"
    "                u8  unk6 : 1;\n"
    "                u8  unk5 : 1;\n"
    "                s8  unk0 : 5;\n"
    "            } unk6;\n"
    "  /* 0x7 */ struct {\n"
    "                u8  unk5 : 3;\n"
    "                u8  unk0 : 5;\n"
    "            } unk7;\n"
    "} CmdType77;"
)
NEIGHBOR_BITFIELDS = (
    "typedef struct {\n"
    "    s8 unk0 : 5;\n"
    "    u8 unk5 : 1;\n"
    "    u8 unk6 : 1;\n"
    "    u8 pad7 : 1;\n"
    "} OtherCommand;"
)
FIXTURE_HEADER = OLD_CMD77 + "\n\n" + NEIGHBOR_BITFIELDS + "\n"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_cmd77_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run_stage(stage: Path) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        encoding="utf-8", errors="replace")


class Cmd77StagingTransform(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        structs = PIN / "include" / "structs.h"
        cls.pinned_structs = (structs.read_text(encoding="utf-8")
                              if structs.is_file() else None)

    def test_transform_exact_layout_and_neighbor_untouched(self):
        text = FIXTURE_HEADER
        if self.pinned_structs is not None:
            self.assertEqual(self.pinned_structs.count(OLD_CMD77), 1)
            self.assertEqual(self.pinned_structs.count(NEW_CMD77), 0)
        staged = self.stager.transform_cmd77_little_endian(text)
        self.assertIn(NEW_CMD77, staged)
        self.assertNotIn(OLD_CMD77, staged)
        self.assertEqual(staged.count("} CmdType77;"), 1)
        self.assertIn(NEIGHBOR_BITFIELDS, staged)
        self.assertEqual(staged.replace(NEW_CMD77, OLD_CMD77),
                         text.replace(OLD_CMD77, OLD_CMD77, 1))
        block = staged[staged.index("typedef struct {\n  /* 0x0 */ u8 unk0;"):
                       staged.index("} CmdType77;")]
        self.assertLess(block.index("u8  pad7 : 1;"),
                        block.index("u8  unk6 : 1;"))
        self.assertLess(block.index("u8  unk6 : 1;"),
                        block.index("u8  unk5 : 1;"))
        self.assertLess(block.index("u8  unk5 : 1;"),
                        block.index("s8  unk0 : 5;"))
        self.assertLess(block.index("u8  unk5 : 3;"),
                        block.index("u8  unk0 : 5;"))

    def test_already_transformed_missing_duplicate_and_drift_fail_closed(self):
        bad_inputs = [
            FIXTURE_HEADER.replace(OLD_CMD77, "/* removed */", 1),
            NEW_CMD77 + "\n",
            FIXTURE_HEADER + "\n" + OLD_CMD77 + "\n",
            FIXTURE_HEADER.replace(OLD_CMD77, OLD_CMD77 + "\n\n" + OLD_CMD77, 1),
            FIXTURE_HEADER.replace(OLD_CMD77, OLD_CMD77 + "\n\n" + NEW_CMD77, 1),
            FIXTURE_HEADER.replace("                s8  unk0 : 5;",
                                   "                s8  unk0 : 6;", 1),
            FIXTURE_HEADER.replace("                s8  unk0 : 5;\n",
                                   "                s8  unk0 : 5; // drift\n", 1),
            FIXTURE_HEADER.replace("                u8  unk5 : 3;\n",
                                   "                u8  unk5:3;\n", 1),
            FIXTURE_HEADER.replace("} CmdType77;", "} CmdType77 ;", 1),
        ]
        for bad in bad_inputs:
            with self.subTest(bad=bad[:100]):
                with self.assertRaises((SystemExit, ValueError)):
                    self.stager.transform_cmd77_little_endian(bad)

    def test_stager_wiring_and_abi_contract(self):
        stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        self.assertIn("def transform_cmd77_little_endian(", stager_text)
        self.assertIn("transform_cmd77_little_endian(structs)", stager_text)
        self.assertLess(
            stager_text.index("transform_cmd61_little_endian(structs)"),
            stager_text.index("transform_cmd77_little_endian(structs)"))
        abi = ABI.read_text(encoding="utf-8")
        for needle in (
                "sizeof(CmdType77) == 8",
                "_Alignof(CmdType77) == 1",
                "offsetof(CmdType77, unk0) == 0",
                "offsetof(CmdType77, unk5) == 5",
                "offsetof(CmdType77, unk6) == 6",
                "offsetof(CmdType77, unk7) == 7",
                "CmdType77 bitfield layout requires a little-endian target"):
            self.assertIn(needle, abi)

    def test_stage_on_pinned_tree_has_fixed_cmd77(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="cmd77_stage_", dir=tests_dir) as tmp:
            stage = Path(tmp) / "stage"
            proc = run_stage(stage)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            staged = (stage / "include" / "structs.h").read_text(
                encoding="utf-8")
            self.assertEqual(staged.count(NEW_CMD77), 1)
            self.assertNotIn(OLD_CMD77, staged)
            self.assertEqual(staged.count("} CmdType77;"), 1)
            manifest = (stage / "manifest.json").read_text(encoding="utf-8")
            self.assertIn("include_files", manifest)

    def test_target_compiler_bitfield_layout(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        cc, objcopy, objdump = DEVKIT_GCC, DEVKIT_OBJCOPY, DEVKIT_OBJDUMP
        if not (cc.is_file() and objcopy.is_file() and objdump.is_file()):
            found_cc = shutil.which("aarch64-none-elf-gcc")
            found_objcopy = shutil.which("aarch64-none-elf-objcopy")
            found_objdump = shutil.which("aarch64-none-elf-objdump")
            if not (found_cc and found_objcopy and found_objdump):
                self.skipTest("devkitA64 target compiler/binutils not installed")
            cc, objcopy, objdump = (Path(found_cc), Path(found_objcopy),
                                    Path(found_objdump))
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="cmd77_target_", dir=tests_dir) as tmp:
            root = Path(tmp)
            stage = root / "stage"
            proc = run_stage(stage)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            header = (stage / "include" / "structs.h").read_text(encoding="utf-8")
            ends = list(re.finditer(r"}\s*CmdType77\s*;", header))
            self.assertEqual(len(ends), 1)
            end = ends[0].end()
            starts = list(re.finditer(r"typedef\s+struct\s*\{", header[:end]))
            self.assertTrue(starts)
            decl = header[starts[-1].start():end]
            src = root / "target_cmd77.c"
            src.write_text(
                "#include <stdint.h>\n"
                "#include <stddef.h>\n"
                "typedef uint8_t u8; typedef int8_t s8; typedef int16_t s16;\n"
                "typedef uint16_t u16; typedef int32_t s32; typedef uint32_t u32;\n"
                + decl + "\n"
                "_Static_assert(sizeof(CmdType77) == 8, \"size\");\n"
                "_Static_assert(_Alignof(CmdType77) == 1, \"align\");\n"
                "_Static_assert(offsetof(CmdType77, unk0) == 0, \"unk0\");\n"
                "_Static_assert(offsetof(CmdType77, unk5) == 5, \"unk5\");\n"
                "_Static_assert(offsetof(CmdType77, unk6) == 6, \"unk6\");\n"
                "_Static_assert(offsetof(CmdType77, unk7) == 7, \"unk7\");\n"
                "s8 read_u0_6(const CmdType77 *c) { return c->unk6.unk0; }\n"
                "u8 read_u5_6(const CmdType77 *c) { return c->unk6.unk5; }\n"
                "u8 read_u6_6(const CmdType77 *c) { return c->unk6.unk6; }\n"
                "u8 read_pad7(const CmdType77 *c) { return c->unk6.pad7; }\n"
                "u8 read_u0_7(const CmdType77 *c) { return c->unk7.unk0; }\n"
                "u8 read_u5_7(const CmdType77 *c) { return c->unk7.unk5; }\n"
                "__attribute__((section(\".cmd77\"), used, aligned(1)))\n"
                "const CmdType77 examples[4] = {\n"
                "    {.unk6 = {.unk0 = -1, .unk5 = 0, .unk6 = 0, .pad7 = 0},\n"
                "     .unk7 = {.unk0 = 1, .unk5 = 0}},\n"
                "    {.unk6 = {.unk0 = 15, .unk5 = 0, .unk6 = 0, .pad7 = 0},\n"
                "     .unk7 = {.unk0 = 31, .unk5 = 7}},\n"
                "    {.unk6 = {.unk0 = -16, .unk5 = 1, .unk6 = 1, .pad7 = 1},\n"
                "     .unk7 = {.unk0 = 0, .unk5 = 0}},\n"
                "    {.unk6 = {.unk0 = 4, .unk5 = 1, .unk6 = 0, .pad7 = 1},\n"
                "     .unk7 = {.unk0 = 2, .unk5 = 5}},\n"
                "};\n",
                encoding="utf-8")
            obj = root / "target_cmd77.o"
            raw = root / "target_cmd77.bin"
            subprocess.run([str(cc), "-std=c11", "-ffreestanding", "-O2",
                            "-c", str(src), "-o", str(obj)], check=True)
            data = obj.read_bytes()
            self.assertEqual(data[:6], b"\x7fELF\x02\x01")
            self.assertEqual(data[18:20], b"\xb7\x00",
                             "expected little-endian AArch64 ELF64 object")
            subprocess.run([str(objcopy), "-j", ".cmd77", "-O", "binary",
                            str(obj), str(raw)], check=True)
            blob = raw.read_bytes()
            self.assertEqual(len(blob), 32)
            self.assertEqual(blob[6::8], bytes([0xF8, 0x78, 0x87, 0x25]))
            self.assertEqual(blob[7::8], bytes([0x08, 0xFF, 0x00, 0x15]))
            dis = subprocess.run([str(objdump), "-d", str(obj)],
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 text=True, encoding="utf-8",
                                 errors="replace", check=True).stdout

            def block(name):
                start = dis.index("<" + name + ">:")
                nxt = dis.find("\n\n", start)
                return dis[start:nxt if nxt != -1 else len(dis)]

            self.assertIn("ldrb", block("read_u0_6"))
            self.assertIn("[x0, #6]", block("read_u0_6"))
            self.assertIn("sbfx", block("read_u0_6"))
            self.assertIn("#3, #5", block("read_u0_6"))
            self.assertIn("ubfx", block("read_u5_6"))
            self.assertIn("#2, #1", block("read_u5_6"))
            self.assertIn("ubfx", block("read_u6_6"))
            self.assertIn("#1, #1", block("read_u6_6"))
            self.assertIn("and", block("read_pad7"))
            self.assertIn("#0x1", block("read_pad7"))
            self.assertIn("[x0, #7]", block("read_u0_7"))
            self.assertIn("ubfx", block("read_u0_7"))
            self.assertIn("ubfx", block("read_u5_7"))
            self.assertIn("#56, #3", block("read_u5_7"))


if __name__ == "__main__":
    unittest.main()
