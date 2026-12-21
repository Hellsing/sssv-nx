"""Synthetic/drift tests for the little-endian CmdType61 staging transform.

The pinned mkst/sssv header declares CmdType61.unk7 with two four-bit fields in
declaration order unk0, unk4. On the big-endian N64 that is high nibble then low
nibble; on little-endian AArch64 GCC/Clang the first declared field occupies the
low nibble. The staging transform swaps only those two declarations so the
serialized operation byte keeps its original N64 bit meaning.

No ROM or console data is used. The full-pin stage and devkitA64 target
compiler checks run only when the pinned mkst/sssv checkout / toolchain exist.
"""

from __future__ import annotations

import importlib.util
import re
import shutil
import struct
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
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
DEVKIT_GCC = Path(r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-gcc.exe")
DEVKIT_OBJCOPY = Path(r"C:\devkitPro\devkitA64\bin\aarch64-none-elf-objcopy.exe")

OLD_CMD61 = (
    "typedef struct {\n"
    "    /* 0x0 */ s16 unk0;\n"
    "    /* 0x2 */ s16 unk2;\n"
    "    /* 0x4 */ s16 unk4;\n"
    "    /* 0x6 */ u8 unk6;\n"
    "    /* 0x7 */ struct {\n"
    "                u8 unk0 : 4;\n"
    "                u8 unk4 : 4;\n"
    "              } unk7;\n"
    "} CmdType61;"
)
NEW_CMD61 = (
    "typedef struct {\n"
    "    /* 0x0 */ s16 unk0;\n"
    "    /* 0x2 */ s16 unk2;\n"
    "    /* 0x4 */ s16 unk4;\n"
    "    /* 0x6 */ u8 unk6;\n"
    "    /* 0x7 */ struct {\n"
    "                u8 unk4 : 4;\n"
    "                u8 unk0 : 4;\n"
    "              } unk7;\n"
    "} CmdType61;"
)
# A neighbor with the same 4+4 bitfield shape must remain untouched by a
# narrowly scoped CmdType61 transform (evidence for later, separate work).
NEIGHBOR_BITFIELDS = (
    "typedef struct {\n"
    "    s8 unk0 : 4;\n"
    "    s8 unk4 : 4;\n"
    "    s8 unk8 : 8;\n"
    "} OtherCommand;"
)
FIXTURE_HEADER = OLD_CMD61 + "\n\n" + NEIGHBOR_BITFIELDS + "\n"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_cmd61_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class Cmd61StagingTransform(unittest.TestCase):
    _shared_stage = None

    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        structs = PIN / "include" / "structs.h"
        cls.pinned_structs = (structs.read_text(encoding="utf-8")
                              if structs.is_file() else None)

    @classmethod
    def _get_shared_stage(cls):
        """Stage the pinned tree once per test process; callers only read it."""
        if cls._shared_stage is not None:
            return cls._shared_stage
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        tmp = tempfile.TemporaryDirectory(prefix="cmd61_stage_", dir=tests_dir)

        def cleanup_shared():
            cls._shared_stage = None
            tmp.cleanup()

        cls.addClassCleanup(cleanup_shared)
        stage = Path(tmp.name) / "stage"
        proc = subprocess.run(
            [sys.executable, str(TOOLS / "stage_game_sources.py"),
             "--sssv", str(PIN), "--stage", str(stage),
             "--pin", PIN_COMMIT, "--repo", str(REPO)],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, encoding="utf-8", errors="replace")
        if proc.returncode != 0:
            raise AssertionError(
                f"stage_game_sources.py failed ({proc.returncode}):\n{proc.stdout}")
        cls._shared_stage = stage
        return stage

    def test_transform_exact_layout_and_neighbor_untouched(self):
        text = FIXTURE_HEADER
        if self.pinned_structs is not None:
            self.assertEqual(self.pinned_structs.count(OLD_CMD61), 1)
            self.assertEqual(self.pinned_structs.count(NEW_CMD61), 0)
        staged = self.stager.transform_cmd61_little_endian(text)
        self.assertIn(NEW_CMD61, staged)
        self.assertNotIn(OLD_CMD61, staged)
        self.assertEqual(staged.count("} CmdType61;"), 1)
        self.assertIn(NEIGHBOR_BITFIELDS, staged)
        # Only the two bitfield declaration lines move; all other lines and
        # serialized offsets stay byte-identical.
        self.assertEqual(
            staged.replace(NEW_CMD61, OLD_CMD61),
            text.replace(OLD_CMD61, OLD_CMD61, 1))
        block = staged[staged.index("typedef struct {\n    /* 0x0 */ s16 unk0;"):
                       staged.index("} CmdType61;")]
        self.assertLess(block.index("u8 unk4 : 4;"),
                        block.index("u8 unk0 : 4;"))

    def test_already_transformed_missing_duplicate_and_drift_fail_closed(self):
        bad_inputs = [
            FIXTURE_HEADER.replace(OLD_CMD61, "/* removed */", 1),
            NEW_CMD61 + "\n",
            FIXTURE_HEADER + "\n" + OLD_CMD61 + "\n",
            FIXTURE_HEADER.replace(OLD_CMD61, OLD_CMD61 + "\n\n" + OLD_CMD61, 1),
            FIXTURE_HEADER.replace(OLD_CMD61, OLD_CMD61 + "\n\n" + NEW_CMD61, 1),
            FIXTURE_HEADER.replace("    /* 0x0 */ s16 unk0;",
                                   "    /* 0x0 */ s16 unk0 ;", 1),
            FIXTURE_HEADER.replace("                u8 unk0 : 4;\n"
                                   "                u8 unk4 : 4;",
                                   "                u8 unk0 : 4;\n\n"
                                   "                u8 unk4 : 4;", 1),
            FIXTURE_HEADER.replace("u8 unk0 : 4;", "u8 unk0:4;", 1),
        ]
        for bad in bad_inputs:
            with self.subTest(bad=bad[:80]):
                with self.assertRaises((SystemExit, ValueError)):
                    self.stager.transform_cmd61_little_endian(bad)

    def test_stager_wiring_and_abi_contract(self):
        stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        self.assertIn("def transform_cmd61_little_endian(", stager_text)
        self.assertIn("transform_cmd61_little_endian(structs)", stager_text)
        self.assertLess(
            stager_text.index("transform_pos_little_endian(structs)"),
            stager_text.index("transform_cmd61_little_endian(structs)"))
        abi = ABI.read_text(encoding="utf-8")
        for needle in (
                "sizeof(CmdType61) == 8",
                "_Alignof(CmdType61) == 2",
                "offsetof(CmdType61, unk0) == 0",
                "offsetof(CmdType61, unk2) == 2",
                "offsetof(CmdType61, unk4) == 4",
                "offsetof(CmdType61, unk6) == 6",
                "offsetof(CmdType61, unk7) == 7",
                "CmdType61 bitfield layout requires a little-endian target"):
            self.assertIn(needle, abi)
        cmake = CMAKE.read_text(encoding="utf-8")
        self.assertIn("src/abi_game_contract.c", cmake)
        game = cmake.index("add_library(sssvnx_game STATIC")
        game_end = cmake.index("\n)", game)
        self.assertIn("src/abi_game_contract.c", cmake[game:game_end])
        compat = cmake.index("add_library(sssvnx_libultra_compat STATIC")
        compat_end = cmake.index("\n)", compat)
        self.assertIn("src/abi_game_contract.c", cmake[compat:compat_end])

    def test_stage_on_pinned_tree_has_fixed_cmd61(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        stage = self._get_shared_stage()
        staged = (stage / "include" / "structs.h").read_text(
            encoding="utf-8")
        self.assertEqual(staged.count(NEW_CMD61), 1)
        self.assertNotIn(OLD_CMD61, staged)
        self.assertEqual(staged.count("} CmdType61;"), 1)
        manifest = (stage / "manifest.json").read_text(encoding="utf-8")
        self.assertIn("include_files", manifest)

    def test_target_compiler_bitfield_layout(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        cc = DEVKIT_GCC
        objcopy = DEVKIT_OBJCOPY
        if not cc.is_file() or not objcopy.is_file():
            found = shutil.which("aarch64-none-elf-gcc")
            found_obj = shutil.which("aarch64-none-elf-objcopy")
            if not found or not found_obj:
                self.skipTest("devkitA64 target compiler not installed")
            cc, objcopy = Path(found), Path(found_obj)
        stage = self._get_shared_stage()
        header = (stage / "include" / "structs.h").read_text(encoding="utf-8")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="cmd61_target_", dir=tests_dir) as tmp:
            root = Path(tmp)
            ends = list(re.finditer(r"}\s*CmdType61\s*;", header))
            self.assertEqual(len(ends), 1)
            end = ends[0].end()
            starts = list(re.finditer(r"typedef\s+struct\s*\{", header[:end]))
            self.assertTrue(starts)
            decl = header[starts[-1].start():end]
            self.assertIn("u8 unk4 : 4;", decl)
            self.assertIn("u8 unk0 : 4;", decl)
            self.assertLess(decl.index("u8 unk4 : 4;"),
                            decl.index("u8 unk0 : 4;"))
            src = root / "target_cmd61.c"
            src.write_text(
                "#include <stdint.h>\n"
                "#include <stddef.h>\n"
                "typedef uint8_t u8; typedef int8_t s8; typedef int16_t s16;\n"
                "typedef uint16_t u16; typedef int32_t s32; typedef uint32_t u32;\n"
                + decl + "\n"
                "_Static_assert(sizeof(CmdType61) == 8, \"size\");\n"
                "_Static_assert(offsetof(CmdType61, unk0) == 0, \"unk0\");\n"
                "_Static_assert(offsetof(CmdType61, unk2) == 2, \"unk2\");\n"
                "_Static_assert(offsetof(CmdType61, unk4) == 4, \"unk4\");\n"
                "_Static_assert(offsetof(CmdType61, unk6) == 6, \"unk6\");\n"
                "_Static_assert(offsetof(CmdType61, unk7) == 7, \"unk7\");\n"
                "__attribute__((section(\".cmd61\"), used, aligned(1)))\n"
                "const CmdType61 examples[3] = {\n"
                "    {.unk7 = {.unk0 = 6, .unk4 = 0}},\n"
                "    {.unk7 = {.unk0 = 1, .unk4 = 3}},\n"
                "    {.unk7 = {.unk0 = 0xA, .unk4 = 0x5}},\n"
                "};\n",
                encoding="utf-8")
            obj = root / "target_cmd61.o"
            raw = root / "target_cmd61.bin"
            subprocess.run([str(cc), "-std=c11", "-ffreestanding", "-c",
                            str(src), "-o", str(obj)], check=True)
            data = obj.read_bytes()
            self.assertEqual(data[:6], b"\x7fELF\x02\x01")
            self.assertEqual(data[18:20], b"\xb7\x00",
                             "expected little-endian AArch64 ELF64 object")
            subprocess.run([str(objcopy), "-j", ".cmd61", "-O", "binary",
                            str(obj), str(raw)], check=True)
            blob = raw.read_bytes()
            self.assertEqual(len(blob), 24)
            self.assertEqual(blob[7::8], bytes([0x60, 0x13, 0xA5]))


if __name__ == "__main__":
    unittest.main()
