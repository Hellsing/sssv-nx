"""Tests for the Overlay-2 generated data groups (gen_overlay2_data.py).

Synthetic fixtures exercise the strict assembly parser and metadata guards.
Real-pin tests read the pinned mkst/sssv checkout and verified local ROM only,
skip when absent, and never commit ROM-derived bytes.
"""

from __future__ import annotations

import hashlib
import importlib.util
import json
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
ROM = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"


def load_tool(name: str, filename: str):
    path = TOOLS / filename
    if not path.is_file():
        return None
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run_python(args, timeout=300):
    return subprocess.run(
        [sys.executable, *[str(a) for a in args]],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        timeout=timeout,
    )


class ParseAsmRegionTest(unittest.TestCase):
    def setUp(self):
        self.gen = load_tool("gen_standalone_region",
                             "gen_standalone_data.py")

    def test_synthetic_mixed_directives_labels_and_alignment(self):
        parse = self.gen.parse_asm_region
        text = "\n".join([
            '.include "macro.inc"',
            "",
            '.section .data, "wa"',
            "",
            "dlabel A",
            "    /* 1000 80001000 7F */ .byte 0x7F",
            "    /* 1001 80001001 */ .ascii \"hi\\n\"",
            "    /* 1004 80001004 */ .byte 0x01",
            ".align 2",
            "    /* 1008 80001008 0002 */ .short 0x0002",
            "    /* 100A 8000100A */ .float 1.0 <1.0>",
            "    /* 100E 8000100E */ .asciz \"z\"",
            ".align 1",
            "    /* 1010 80001010 0000002A */ .word 0x0000002A",
            "enddlabel A",
            "",
            "dlabel B",
            "    /* 1014 80001014 */ .byte 0xFF",
            "enddlabel B",
        ]) + "\n"
        parsed = parse(text, 0x1000, 0x80001000, 0x15)
        self.assertEqual(parsed["labels"], {"A": 0, "B": 0x14})
        self.assertEqual(parsed["label_order"], ["A", "B"])
        raw = parsed["raw"]
        self.assertEqual(len(raw), 0x15)
        self.assertEqual(raw[0:1], b"\x7f")
        self.assertEqual(raw[1:4], b"hi\n")
        self.assertEqual(raw[4:5], b"\x01")
        self.assertEqual(raw[5:8], b"\x00\x00\x00")
        self.assertEqual(raw[8:10], b"\x00\x02")
        self.assertEqual(raw[10:14], struct.pack(">f", 1.0))
        self.assertEqual(raw[14:16], b"z\x00")
        self.assertEqual(raw[16:20], b"\x00\x00\x00\x2a")
        self.assertEqual(raw[20], 0xFF)

    def test_drift_and_malformed_asm_fail_closed(self):
        parse = self.gen.parse_asm_region
        base = (
            '.include "macro.inc"\n'
            '.section .data, "wa"\n'
            "dlabel A\n"
            "    /* 1000 80001000 01 */ .byte 0x01\n"
            "    /* 1001 80001001 0002 */ .short 0x0002\n"
            "enddlabel A\n"
        )
        parsed = parse(base, 0x1000, 0x80001000, 3)
        self.assertEqual(parsed["raw"], b"\x01\x00\x02")

        cases = {
            "rom_drift": base.replace("/* 1001", "/* 1002", 1),
            "vram_drift": base.replace("80001001", "80001002", 1),
            "bad_comment_value":
                base.replace("01 */ .byte 0x01", "02 */ .byte 0x01", 1),
            "duplicate_label":
                base.replace("enddlabel A", "enddlabel A\ndlabel A", 1),
            "unknown_end": base.replace("enddlabel A", "enddlabel Z", 1),
            "unterminated": base.replace("enddlabel A\n", "", 1),
            "truncated": base.replace(
                "    /* 1001 80001001 0002 */ .short 0x0002\n", "", 1),
            "extra_byte": base.replace(
                "enddlabel A",
                "    /* 1003 80001003 */ .byte 0x03\nenddlabel A", 1),
            "value_range":
                base.replace(".byte 0x01", ".byte 0x100", 1),
            "bad_directive":
                base.replace(".short 0x0002", ".hword 0x0002", 1),
            "bad_exponent": base.replace(
                "dlabel A", ".align 17\ndlabel A", 1),
            "bad_float": base.replace(
                ".short 0x0002", ".float not_a_float <x>", 1),
            "label_outside":
                base.replace("enddlabel A",
                             "    /* 1003 80001003 */ .byte 0x03\n"
                             "dlabel B\nenddlabel B\nenddlabel A", 1),
        }
        for label, text in cases.items():
            with self.subTest(case=label):
                self.assertNotEqual(text, base, label)
                with self.assertRaises(ValueError):
                    parse(text, 0x1000, 0x80001000, 3)


class RegionMetadataTest(unittest.TestCase):
    def setUp(self):
        self.mod = load_tool("gen_overlay2_metadata",
                             "gen_overlay2_data.py")

    def write_root(self, td, yaml_text, ld_text):
        root = Path(td)
        (root / "sssv.us.yaml").write_text(yaml_text, encoding="utf-8")
        (root / "sssv.us.ld").write_text(ld_text, encoding="utf-8")
        return root

    def test_region_metadata_accepts_and_rejects_drift(self):
        region = self.mod.REGION_DEFS["2CB20"]
        yaml_ok = (
            "segments:\n"
            "  - name: main\n"
            "    subsegments:\n"
            "      - [0x2CB20, data, foo]\n"
            "      - [0x2CB30, .data, bar]\n"
        )
        ld_ok = (
            "    _data__s = .;\n"
            "    build/asm/data/2CB20.data.s.o(.data*);\n"
        )
        with tempfile.TemporaryDirectory() as td:
            root = self.write_root(td, yaml_ok, ld_ok)
            self.mod.verify_region_metadata(str(root), "2CB20", region)

            bad_yaml = yaml_ok.replace("0x2CB30", "0x2CB40")
            root = self.write_root(td, bad_yaml, ld_ok)
            with self.assertRaises(ValueError):
                self.mod.verify_region_metadata(str(root), "2CB20", region)

            root = self.write_root(td, yaml_ok,
                                   ld_ok.replace("2CB20.data.s", "OTHER"))
            with self.assertRaises(ValueError):
                self.mod.verify_region_metadata(str(root), "2CB20", region)

            bad_type = yaml_ok.replace("[0x2CB20, data, foo]",
                                       "[0x2CB20, .rodata, foo]")
            root = self.write_root(td, bad_type, ld_ok)
            with self.assertRaises(ValueError):
                self.mod.verify_region_metadata(str(root), "2CB20", region)


class Overlay2RealDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.mod = load_tool("gen_overlay2_real", "gen_overlay2_data.py")
        cls.tmp = None
        cls.table_path = None
        cls.skip_reason = None
        cls.setup_error = None
        req = [
            PIN / "sssv.us.yaml", PIN / "sssv.us.ld",
            PIN / "asm" / "data" / "sssv" / "animals" / "gorilla.data.s",
            ROM,
        ]
        missing = [str(p) for p in req if not p.is_file()]
        if missing:
            cls.skip_reason = "pinned source/ROM missing: " + ", ".join(missing)
            return
        if cls.mod is None:
            cls.skip_reason = "gen_overlay2_data.py missing"
            return
        cls.tmp = tempfile.TemporaryDirectory()
        out_dir = Path(cls.tmp.name) / "rom_stage"
        proc = subprocess.run(
            [sys.executable, str(TOOLS / "gen_rom_segments.py"),
             "--sssv", str(PIN), "--rom", str(ROM),
             "--out-dir", str(out_dir), "--all-images",
             "--overlay2-linked"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            timeout=240,
        )
        if proc.returncode != 0:
            cls.setup_error = (
                f"gen_rom_segments failed rc={proc.returncode}: {proc.stderr}")
            return
        cls.table_path = out_dir / "rom_assets.json"
        if not cls.table_path.is_file():
            cls.setup_error = "gen_rom_segments did not write rom_assets.json"

    @classmethod
    def tearDownClass(cls):
        if cls.tmp is not None:
            cls.tmp.cleanup()

    def require_setup(self):
        if self.skip_reason:
            self.skipTest(self.skip_reason)
        self.assertIsNone(self.setup_error, self.setup_error)
        return self.mod

    def generate(self, out_dir, groups=None):
        out_dir = Path(out_dir)
        manifest = out_dir / "manifest.json"
        args = [
            TOOLS / "gen_overlay2_data.py",
            "--sssv", PIN, "--rom", ROM, "--table", self.table_path,
            "--out-dir", out_dir, "--manifest", manifest,
        ]
        if groups is not None:
            args.extend(["--groups", groups])
        proc = run_python(args)
        self.assertEqual(proc.returncode, 0,
                         f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}")
        self.assertIn("SSSV_NATIVE_OVERLAY2_DATA", proc.stdout)
        return json.loads(manifest.read_text(encoding="utf-8")), manifest

    def test_full_manifest_counts_aliases_and_determinism(self):
        self.require_setup()
        with tempfile.TemporaryDirectory() as td:
            m1, p1 = self.generate(Path(td) / "a")
            m2, p2 = self.generate(Path(td) / "b")
            self.assertEqual(m1["counts"]["symbols_by_group"],
                             {"gorilla": 20, "pose": 56,
                              "independent": 32, "particles": 4})
            self.assertEqual(m1["counts"]["aliases"], 0)
            self.assertEqual(m1["counts"]["total_symbols"], 112)
            self.assertEqual(len(m1["symbols"]), 112)
            self.assertEqual(len(m1["files"]), 21)
            self.assertNotIn("D_803A231C_7B39CC", m1["symbols"])
            self.assertNotIn("D_803A231C_7B39CC", m1["aliases"])
            self.assertIn("D_803A5590_7B6C40", m1["symbols"])
            self.assertEqual(m1["symbols"]["D_803A52E8_7B6998"]["dims"], [18])
            self.assertEqual(m1["symbols"]["D_803A52E8_7B6998"]["size"], 72)
            self.assertEqual(m1["symbols"]["D_803A5330_7B69E0"]["size"], 2)
            self.assertEqual(
                m1["symbols"]["D_803A5330_7B69E0"]["source_offset"], 0x60)
            self.assertEqual(p1.read_text(encoding="utf-8"),
                             p2.read_text(encoding="utf-8"))
            for name in m1["files"]:
                a = (Path(td) / "a" / name).read_bytes()
                b = (Path(td) / "b" / name).read_bytes()
                self.assertEqual(a, b, name)
                self.assertEqual(hashlib.sha256(a).hexdigest().upper(),
                                 m1["files"][name]["sha256"])

    def test_group_batches_isolate_symbols(self):
        self.require_setup()
        with tempfile.TemporaryDirectory() as td:
            m, _ = self.generate(Path(td) / "g1", groups="gorilla")
            self.assertEqual(len(m["symbols"]), 20)
            self.assertEqual(m["aliases"], {})
            self.assertTrue(all(s["file"] == "sssvnx_gorilla_data.c"
                                for s in m["symbols"].values()))
            self.assertIn("sssvnx_particle_data.c", m["files"])

            m2, _ = self.generate(Path(td) / "g2", groups="gorilla,pose")
            self.assertEqual(len(m2["symbols"]), 76)
            self.assertEqual(len(m2["aliases"]), 0)
            self.assertTrue(all("D_803B53" in name or "D_803B54" in name or
                                "D_803B55" in name or "D_803A53" in name or
                                "D_803B4" in name or "D_803B5" in name or
                                "D_803B49" in name or "D_803B50" in name or
                                "D_803B51" in name or "D_803B52" in name
                                for name in m2["symbols"]))

            m3, _ = self.generate(Path(td) / "g3",
                                  groups="gorilla,pose,independent")
            self.assertEqual(len(m3["symbols"]), 108)
            self.assertEqual(len(m3["aliases"]), 0)
            self.assertIn("D_803A5590_7B6C40", m3["symbols"])
            self.assertNotIn("D_803A1BB0_7B3260", m3["symbols"])

    def test_generated_sources_typed_and_no_particle_alias_symbol(self):
        self.require_setup()
        with tempfile.TemporaryDirectory() as td:
            self.generate(Path(td))
            gorilla = (Path(td) / "sssvnx_gorilla_data.c").read_text(
                encoding="utf-8")
            self.assertIn("s16 D_803B54A8_7C6B58[6]", gorilla)
            self.assertIn("s16 D_803B555C_7C6C0C[12]", gorilla)
            self.assertNotIn("struct076", gorilla)
            ind = (Path(td) / "sssvnx_independent_707310.c").read_text(
                encoding="utf-8")
            self.assertIn("s32 D_803A52E8_7B6998[18]", ind)
            self.assertIn("s16 D_803A5330_7B69E0 = 0;", ind)
            self.assertNotIn("__asm__", ind)
            particle = (Path(td) / "sssvnx_particle_data.c").read_text(
                encoding="utf-8")
            self.assertIn("struct099 D_803A20C0_7B3770[136]", particle)
            self.assertIn("s16 D_803A2C00_7B42B0[64][3]", particle)
            self.assertNotIn("D_803A231C_7B39CC", particle)
            cont = (Path(td) / "sssvnx_independent_716900_cont.c").read_text(
                encoding="utf-8")
            self.assertIn("s32 D_803A5590_7B6C40[72]", cont)

    def test_wrong_rom_hash_and_bad_group_fail_closed(self):
        self.require_setup()
        with tempfile.TemporaryDirectory() as td:
            table = json.loads(self.table_path.read_text(encoding="utf-8"))
            table["rom"]["sha256"] = "00" * 32
            bad_table = Path(td) / "bad_table.json"
            bad_table.write_text(json.dumps(table), encoding="utf-8")
            proc = run_python([
                TOOLS / "gen_overlay2_data.py",
                "--sssv", PIN, "--rom", ROM, "--table", bad_table,
                "--out-dir", Path(td) / "out",
                "--manifest", Path(td) / "manifest.json",
            ])
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("ROM SHA-256", proc.stderr)
            proc = run_python([
                TOOLS / "gen_overlay2_data.py",
                "--sssv", PIN, "--rom", ROM, "--table", self.table_path,
                "--out-dir", Path(td) / "out2",
                "--manifest", Path(td) / "manifest2.json",
                "--groups", "bogus",
            ])
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("unknown group", proc.stderr)


class ModelBuilderAlignmentGuardTest(unittest.TestCase):
    def test_misaligned_symbol_offset_fails_closed(self):
        mod = load_tool("gen_overlay2_guard", "gen_overlay2_data.py")
        regions = {
            "2CB20": {
                "raw": bytes(16),
                "labels": {"D_80151424": 4},
                "label_order": ["D_80151424"],
                "directives": [],
            },
        }
        builder = mod.ModelBuilder(regions)
        builder.add_symbol("2CB20", "D_80151424", "s16", [], offset=4, align=4)
        with self.assertRaises(ValueError):
            builder.add_chunk(
                "sssvnx_independent_2CB20.c", "bad_align", "2CB20", 1, 16,
                "independent", ["D_80151424"])


class Overlay2ExtendedWiringTest(unittest.TestCase):
    def test_cmake_references_overlay2_generator_and_sources(self):
        text = CMAKE.read_text(encoding="utf-8", errors="replace")
        required = (
            "gen_overlay2_data.py",
            "sssvnx_overlay2_data.json",
            "sssvnx_gorilla_data.c",
            "sssvnx_pose_707310.c",
            "sssvnx_pose_rabbit.c",
            "sssvnx_particle_data.c",
            "sssvnx_independent_716900_cont.c",
            "asm/data/overlay2_6DCA10.data.s",
            "asm/data/sssv/animals/gorilla.data.s",
            "asm/data/sssv/animals/rabbit.data.s",
            "src.us/overlay2_7312E0.c",
            "src.us/overlay2_6DCA10.c",
            "src.us/overlay2_707310.c",
            "src.us/sssv/animals/rabbit.c",
            "src.us/sssv/animals/scorpion.c",
        )
        for token in required:
            with self.subTest(token=token):
                self.assertIn(token, text)

    def test_only_on_stages_consumer_fixes_and_generates_data(self):
        source = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8", errors="replace")
        for token in ("transform_gorilla_pose_decls",
                      "transform_rabbit_pose_decls",
                      "transform_scorpion_pose_decls",
                      "transform_707310_d52e8_tail",
                      "transform_6dca10_particle_alias",
                      "overlay2_code_files"):
            with self.subTest(token=token):
                self.assertIn(token, source)
        cmake = CMAKE.read_text(encoding="utf-8", errors="replace")
        pos_invoke = cmake.index("tools/gen_overlay2_data.py")
        overlay_guard = cmake.rfind("if(SSSVNX_NATIVE_OVERLAY2_LINKED)",
                                   0, pos_invoke)
        self.assertGreaterEqual(overlay_guard, 0)
        self.assertTrue(cmake[overlay_guard:pos_invoke].count(
            "if(SSSVNX_NATIVE_OVERLAY2_LINKED)") >= 1)


if __name__ == "__main__":
    unittest.main()
