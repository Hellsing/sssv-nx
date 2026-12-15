"""TDD coverage for the overlay-2 data closure (7C6F90 + Dan animation).

These tests intentionally exercise only public tool seams and pinned metadata.
The synthetic fixtures never embed ROM-derived tables. Local-data tests use the
sibling pinned checkout and the verified cartridge image when present and skip
otherwise.
"""

from __future__ import annotations

import hashlib
import importlib.util
import json
import re
import shutil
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


def run_python(args, timeout=180):
    return subprocess.run(
        [sys.executable, *[str(a) for a in args]],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        timeout=timeout,
    )


def require_attr(case: unittest.TestCase, module, name: str, label: str = "module"):
    case.assertIsNotNone(module, f"{label} must exist")
    case.assertTrue(hasattr(module, name), f"{label} must define {name}")
    return getattr(module, name)


_C_INT_TOKEN_RE = re.compile(r"-?(?:0x[0-9A-Fa-f]+|\d+)[uUlL]*")


def parse_c_int(token: str) -> int:
    text = token.strip()
    sign = 1
    if text.startswith("-"):
        sign = -1
        text = text[1:]
    elif text.startswith("+"):
        text = text[1:]
    text = text.rstrip("uUlL")
    return sign * int(text, 0)


def parse_int_literals(body: str):
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    body = re.sub(r"//[^\n]*", "", body)
    return [parse_c_int(tok) for tok in _C_INT_TOKEN_RE.findall(body)]


def extract_rig_array_values(text: str, symbol: str):
    m = re.search(
        rf"RigKeyframe\s+{re.escape(symbol)}\s*\[[^\]]*\]\s*=\s*\{{(.*?)\}}\s*;",
        text,
        re.S,
    )
    if m is None:
        return None
    return parse_int_literals(m.group(1))


def extract_rig_animation_tokens(text: str, symbol: str):
    m = re.search(
        rf"RigAnimation\s+{re.escape(symbol)}\s*=\s*\{{(.*?)\}}\s*;",
        text,
        re.S,
    )
    if m is None:
        return None
    return [tok.strip() for tok in m.group(1).split(",") if tok.strip()]


# ---------------------------------------------------------------------------
# A. gen_standalone_data.py: SCHEMA_7C6F90 / parse_asm_array / decode_array /
#    emit_array_c / verify_7C6F90_boundaries / CLI
# ---------------------------------------------------------------------------


def pack_7c6f90_raw(rows, remainder: bytes) -> bytes:
    raw = bytearray()
    for row in rows:
        assert len(row) == 7
        raw.extend(struct.pack(">7h", *row))
    raw.extend(remainder)
    return bytes(raw)


def make_7c6f90_asm(raw: bytes, schema) -> str:
    assert len(raw) == schema["total_size"]
    lines = [
        '.include "macro.inc"',
        "",
        '.section .data, "wa"',
        "",
        f"nonmatching {schema['label']}",
        "",
        f"dlabel {schema['label']}",
    ]
    for offset in range(0, len(raw), 2):
        value = int.from_bytes(raw[offset:offset + 2], "big")
        rom = schema["rom_start"] + offset
        vram = schema["vram_start"] + offset
        lines.append(f"    /* {rom:06X} {vram:08X} */ .short 0x{value:04X}")
    lines.append(f"enddlabel {schema['label']}")
    return "\n".join(lines) + "\n"


def make_7c6f90_values():
    rows = [[0] * 7 for _ in range(68)]
    rows[0] = [-32768, 32767, -1, 1, -2, 2, 0]
    rows[1] = [7, 6, 5, 4, 3, 2, 1]
    rows[67] = [192, 56, 88, 98, 202, 206, 210]
    remainder = bytes((i * 7 + 3) & 0xFF for i in range(0x88))
    return rows, remainder


GOOD_BOUNDARY_YAML = """name: synthetic
segments:
  - name: main
    type: code
    vram: 0x80300000
    start: 0x7C0000
    subsegments:
      - [0x7C6F90, data]
      - [0x7C73D0, .data, sssv/behaviours]
"""

GOOD_BOUNDARY_LD = """    _7C6F90_data__s = .;
    build/asm/data/7C6F90.data.s.o(.data*);
"""


class StandaloneArray7C6F90SchemaTest(unittest.TestCase):
    def setUp(self):
        self.gen = load_tool("gen_standalone_data_schema", "gen_standalone_data.py")

    def test_schema_constant_fields_and_row_layout(self):
        schema = require_attr(self, self.gen, "SCHEMA_7C6F90",
                              "gen_standalone_data.py")
        self.assertIsInstance(schema["name"], str)
        self.assertIn("7C6F90", schema["name"])
        self.assertEqual(schema["kind"], "array")
        self.assertEqual(schema["rom_start"], 0x7C6F90)
        self.assertEqual(schema["rom_end"], 0x7C73D0)
        self.assertEqual(schema["vram_start"], 0x803B58E0)
        self.assertEqual(schema["label"], "D_803B58E0_7C6F90")
        self.assertEqual(schema["array_ctype"], "struct107")
        self.assertEqual(schema["rows"], 68)
        self.assertEqual(schema["stride"], 14)
        self.assertEqual(schema["total_size"], 0x440)
        self.assertEqual(schema["array_bytes"], 0x3B8)
        self.assertEqual(schema["remainder_bytes"], 0x88)
        self.assertEqual(schema["array_bytes"] + schema["remainder_bytes"],
                         schema["total_size"])
        fields = schema["row_fields"]
        self.assertEqual(len(fields), 7)
        expected = [
            ("unk0", 0), ("unk2", 2), ("unk4", 4), ("unk6", 6),
            ("unk8", 8), ("unkA", 0xA), ("unkC", 0xC),
        ]
        for field, (name, offset) in zip(fields, expected):
            self.assertEqual(field["name"], name)
            self.assertEqual(field["offset"], offset)
            self.assertEqual(field["kind"], "s16")
            self.assertEqual(field["ctype"], "int16_t")
            if "size" in field:
                self.assertEqual(field["size"], 2)

    def test_legacy_7c79c0_schema_still_compatible(self):
        schema = require_attr(self, self.gen, "SCHEMA_7C79C0",
                              "gen_standalone_data.py")
        gen = self.gen
        for name in ("parse_asm", "decode_region", "emit_c"):
            require_attr(self, gen, name, "gen_standalone_data.py")
        self.assertEqual(schema["rom_start"], 0x7C79C0)
        self.assertEqual(schema["rom_end"], 0x7C79D0)
        self.assertEqual(schema["total_size"], 16)
        decoded = gen.decode_region(bytes(16), schema)
        self.assertEqual(len(decoded["fields"]), 4)


class StandaloneArray7C6F90ParseTest(unittest.TestCase):
    def setUp(self):
        self.gen = load_tool("gen_standalone_data_parse", "gen_standalone_data.py")

    def test_parse_synthetic_array_with_signed_rows_and_nonzero_remainder(self):
        parse = require_attr(self, self.gen, "parse_asm_array",
                             "gen_standalone_data.py")
        schema = require_attr(self, self.gen, "SCHEMA_7C6F90",
                              "gen_standalone_data.py")
        rows, remainder = make_7c6f90_values()
        raw = pack_7c6f90_raw(rows, remainder)
        text = make_7c6f90_asm(raw, schema)
        parsed = parse(text)
        self.assertEqual(set(parsed) >= {"raw", "rows", "remainder", "directives"},
                         True)
        self.assertEqual(parsed["raw"], raw)
        self.assertEqual(len(parsed["raw"]), schema["total_size"])
        self.assertEqual(len(parsed["rows"]), 68)
        self.assertEqual(parsed["rows"][0],
                         [-32768, 32767, -1, 1, -2, 2, 0])
        self.assertEqual(parsed["rows"][1], [7, 6, 5, 4, 3, 2, 1])
        self.assertEqual(parsed["rows"][67],
                         [192, 56, 88, 98, 202, 206, 210])
        self.assertEqual(parsed["remainder"], remainder)
        self.assertEqual(len(parsed["remainder"]), schema["remainder_bytes"])
        self.assertEqual(len(parsed["directives"]), schema["total_size"] // 2)

    def test_parse_asm_array_rejects_layout_and_length_drift(self):
        parse = require_attr(self, self.gen, "parse_asm_array",
                             "gen_standalone_data.py")
        schema = require_attr(self, self.gen, "SCHEMA_7C6F90",
                              "gen_standalone_data.py")
        raw = pack_7c6f90_raw([[0] * 7 for _ in range(68)], bytes(0x88))
        base = make_7c6f90_asm(raw, schema)

        first_line = "    /* 7C6F90 803B58E0 */ .short 0x0000"
        last_short = "    /* 7C73CE 803B5D1E */ .short 0x0000"
        end_label = f"enddlabel {schema['label']}"
        self.assertIn(first_line, base)
        self.assertIn(last_short, base)

        cases = {
            "wrong_label": base.replace(f"dlabel {schema['label']}",
                                        "dlabel D_803B58E0_7C6F91", 1),
            "wrong_end_label": base.replace(end_label, "enddlabel OTHER", 1),
            "rom_drift": base.replace(first_line,
                                      "    /* 7C6F92 803B58E0 */ .short 0x0000", 1),
            "vram_drift": base.replace(first_line,
                                       "    /* 7C6F90 803B58E2 */ .short 0x0000", 1),
            "width_not_short": base.replace(first_line,
                                             "    /* 7C6F90 803B58E0 */ .word 0x00000000", 1),
            "truncated": base.replace(last_short + "\n", "", 1),
            "extra": base.replace(
                end_label,
                "    /* 7C73D0 803B5D20 */ .short 0x0000\n" + end_label, 1),
        }
        for label, text in cases.items():
            self.assertNotEqual(text, base, label)
            with self.subTest(case=label):
                with self.assertRaises(ValueError):
                    parse(text)

    def test_verify_boundaries_pinned_and_synthetic_drift_rejection(self):
        verify = require_attr(self, self.gen, "verify_7C6F90_boundaries",
                              "gen_standalone_data.py")
        with tempfile.TemporaryDirectory() as td:
            root = Path(td) / "pin"
            root.mkdir()
            yaml_path = root / "sssv.us.yaml"
            ld_path = root / "sssv.us.ld"
            yaml_path.write_text(GOOD_BOUNDARY_YAML, encoding="utf-8", newline="\n")
            ld_path.write_text(GOOD_BOUNDARY_LD, encoding="utf-8", newline="\n")
            result = verify(str(root))
            self.assertEqual(result["rom_start"], 0x7C6F90)
            self.assertEqual(result["rom_end"], 0x7C73D0)

            drift_cases = (
                ("yaml_next_offset",
                 GOOD_BOUNDARY_YAML.replace("0x7C73D0", "0x7C73E0"),
                 GOOD_BOUNDARY_LD),
                ("yaml_entry_type",
                 GOOD_BOUNDARY_YAML.replace("[0x7C6F90, data]", "[0x7C6F90, .data]"),
                 GOOD_BOUNDARY_LD),
                ("yaml_not_immediately_followed",
                 GOOD_BOUNDARY_YAML.replace(
                     "      - [0x7C73D0, .data, sssv/behaviours]",
                     "      - [0x7C70D0, data]\n"
                     "      - [0x7C73D0, .data, sssv/behaviours]"),
                 GOOD_BOUNDARY_LD),
                ("ld_object_reference",
                 GOOD_BOUNDARY_YAML,
                 GOOD_BOUNDARY_LD.replace("7C6F90.data.s.o", "7C79C0.data.s.o")),
            )
            for label, yaml_text, ld_text in drift_cases:
                with self.subTest(case=label):
                    yaml_path.write_text(yaml_text, encoding="utf-8", newline="\n")
                    ld_path.write_text(ld_text, encoding="utf-8", newline="\n")
                    with self.assertRaises(ValueError):
                        verify(str(root))

        pinned_yaml = PIN / "sssv.us.yaml"
        pinned_ld = PIN / "sssv.us.ld"
        if not (pinned_yaml.is_file() and pinned_ld.is_file()):
            self.skipTest("pinned sssv metadata not present")
        result = verify(str(PIN))
        self.assertEqual(result["rom_start"], 0x7C6F90)
        self.assertEqual(result["rom_end"], 0x7C73D0)


class StandaloneArray7C6F90DecodeEmitTest(unittest.TestCase):
    def setUp(self):
        self.gen = load_tool("gen_standalone_data_decode", "gen_standalone_data.py")

    def test_decode_array_explicit_14_byte_stride_and_length_checks(self):
        decode = require_attr(self, self.gen, "decode_array",
                              "gen_standalone_data.py")
        rows, remainder = make_7c6f90_values()
        raw = pack_7c6f90_raw(rows, remainder)
        decoded = decode(raw)
        self.assertEqual(decoded["raw"], raw)
        self.assertEqual(decoded["rows"], rows)
        self.assertEqual(decoded["remainder"], remainder)
        self.assertEqual(len(decoded["remainder"]), 0x88)
        # The second row starts at byte 14, not 16.
        self.assertEqual(decoded["rows"][1][0], 7)
        self.assertEqual(int.from_bytes(raw[14:16], "big"), 7)
        self.assertNotEqual(decoded["rows"][1][0],
                            int.from_bytes(raw[16:18], "big"))

        for bad in (b"", raw[:-1], raw[:-2], raw + b"\x00", raw[:0x3B8]):
            with self.subTest(length=len(bad)):
                with self.assertRaises(ValueError):
                    decode(bad)

    def test_emit_array_c_preserves_rows_signed_values_and_remainder(self):
        decode = require_attr(self, self.gen, "decode_array",
                              "gen_standalone_data.py")
        emit = require_attr(self, self.gen, "emit_array_c",
                            "gen_standalone_data.py")
        schema = require_attr(self, self.gen, "SCHEMA_7C6F90",
                              "gen_standalone_data.py")
        rows, remainder = make_7c6f90_values()
        # Include obvious nonzero remainder bytes that must be preserved.
        remainder = bytes([0xA5, 0x5A, 0xFF, 0x00, 0x80, 0x7F]) + remainder[6:]
        raw = pack_7c6f90_raw(rows, remainder)
        source = emit(raw, schema, "synthetic-7C6F90")
        self.assertIn("#include <ultra64.h>", source)
        self.assertIn('#include "common.h"', source)
        self.assertIn("synthetic-7C6F90", source)
        self.assertRegex(
            source,
            r"_Static_assert\s*\(\s*sizeof\s*\(\s*struct107\s*\)\s*==\s*14",
        )
        m = re.search(
            r"struct107\s+D_803B58E0_7C6F90\s*\[\s*68\s*\]\s*=\s*\{(.*?)\}\s*;",
            source,
            re.S,
        )
        self.assertIsNotNone(m, "typed struct107 array definition missing")
        emitted_rows = []
        for row_match in re.finditer(r"\{([^{}]*)\}", m.group(1)):
            values = parse_int_literals(row_match.group(1))
            if values:
                emitted_rows.append(values)
        # A flat initializer without per-row braces is also acceptable.
        if not emitted_rows:
            values = parse_int_literals(m.group(1))
            self.assertEqual(len(values), 68 * 7)
            emitted_rows = [values[i * 7:(i + 1) * 7] for i in range(68)]
        self.assertEqual(emitted_rows, rows)
        self.assertIn("-32768", source)
        self.assertIn("32767", source)

        rem = re.search(
            r"(?:uint8_t|unsigned\s+char|u8)\s+([A-Za-z_]\w*)\s*"
            r"\[\s*(?:0x88|136)\s*U?\s*\]\s*=\s*\{([^}]*)\}\s*;",
            source,
            re.S,
        )
        self.assertIsNotNone(rem, "explicit 0x88-byte remainder array missing")
        rem_bytes = bytes(v & 0xFF for v in parse_int_literals(rem.group(2)))
        self.assertEqual(rem_bytes, remainder)
        self.assertIn("0xA5", source)

        decoded = decode(raw)
        emitted_again = emit(decoded, schema, "synthetic-7C6F90")
        self.assertEqual(emitted_again, source)


class StandaloneArray7C6F90RealPinTest(unittest.TestCase):
    def setUp(self):
        self.gen = load_tool("gen_standalone_data_real", "gen_standalone_data.py")

    def test_pinned_asm_rows_match_behaviours_table_and_emit(self):
        asm_path = PIN / "asm" / "data" / "7C6F90.data.s"
        behaviours = PIN / "src.us" / "sssv" / "behaviours.c"
        if not (asm_path.is_file() and behaviours.is_file()):
            self.skipTest("pinned 7C6F90 asm/behaviours source not present")
        parse = require_attr(self, self.gen, "parse_asm_array",
                             "gen_standalone_data.py")
        decode = require_attr(self, self.gen, "decode_array",
                              "gen_standalone_data.py")
        emit = require_attr(self, self.gen, "emit_array_c",
                            "gen_standalone_data.py")
        schema = require_attr(self, self.gen, "SCHEMA_7C6F90",
                              "gen_standalone_data.py")

        parsed = parse(asm_path.read_text(encoding="utf-8", errors="replace"))
        self.assertEqual(len(parsed["raw"]), 0x440)
        self.assertEqual(len(parsed["rows"]), 68)
        self.assertEqual(parsed["rows"][0],
                         [125, 53, 88, 118, 198, 205, 211])
        self.assertEqual(parsed["rows"][-1],
                         [192, 56, 88, 98, 202, 206, 210])
        self.assertEqual(parsed["remainder"], bytes(0x88))
        decoded = decode(parsed["raw"])
        self.assertEqual(decoded["rows"], parsed["rows"])
        self.assertEqual(decoded["remainder"], bytes(0x88))

        text = behaviours.read_text(encoding="utf-8", errors="replace")
        block = text.split("struct107 D_803B58E0_7C6F90[68] = {", 1)[1]
        block = block.split("};", 1)[0]
        table_rows = []
        for match in re.finditer(r"\{\s*([^{}]+?)\s*\}", block):
            values = [parse_c_int(tok) for tok in match.group(1).split(",") if tok.strip()]
            table_rows.append(values)
        self.assertEqual(len(table_rows), 68)
        self.assertEqual(table_rows, parsed["rows"])
        self.assertEqual(table_rows[0], [125, 53, 88, 118, 198, 205, 211])
        self.assertEqual(table_rows[-1], [192, 56, 88, 98, 202, 206, 210])

        source = emit(parsed["raw"], schema, str(asm_path))
        self.assertIn("struct107 D_803B58E0_7C6F90[68]", source)
        m = re.search(
            r"struct107\s+D_803B58E0_7C6F90\s*\[\s*68\s*\]\s*=\s*\{(.*?)\}\s*;",
            source,
            re.S,
        )
        self.assertIsNotNone(m)
        emitted_rows = []
        for row_match in re.finditer(r"\{([^{}]*)\}", m.group(1)):
            values = parse_int_literals(row_match.group(1))
            if values:
                emitted_rows.append(values)
        if not emitted_rows:
            values = parse_int_literals(m.group(1))
            emitted_rows = [values[i * 7:(i + 1) * 7] for i in range(68)]
        self.assertEqual(emitted_rows, table_rows)

    def test_cli_group_7C6F90_with_sssv_and_asm(self):
        asm_path = PIN / "asm" / "data" / "7C6F90.data.s"
        if not (asm_path.is_file() and (PIN / "sssv.us.yaml").is_file()):
            self.skipTest("pinned sssv metadata/asm not present")
        with tempfile.TemporaryDirectory() as td:
            out_path = Path(td) / "sssvnx_standalone_data_7C6F90.c"
            proc = run_python([
                TOOLS / "gen_standalone_data.py",
                "--group", "7C6F90",
                "--sssv", PIN,
                "--asm", asm_path,
                "--out", out_path,
            ])
            self.assertEqual(proc.returncode, 0,
                             f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}")
            self.assertTrue(out_path.is_file())
            text = out_path.read_text(encoding="utf-8")
            self.assertIn("#include <ultra64.h>", text)
            self.assertIn('#include "common.h"', text)
            self.assertIn("struct107 D_803B58E0_7C6F90[68]", text)


# ---------------------------------------------------------------------------
# B. gen_dan_data.py
# ---------------------------------------------------------------------------


def make_dan_segment(mod, *, leading=-2, segment_vram=0x803FDEC0,
                     rig_offset=0x200, size=0x400):
    seg = bytearray(size)
    struct.pack_into(">h", seg, rig_offset, leading)

    def put_track(index, offset, count, keyframes):
        desc = rig_offset + mod.DESCRIPTOR_OFFSET + index * mod.DESCRIPTOR_SIZE
        if offset is None:
            struct.pack_into(">IhH", seg, desc, 0, 0, 0)
            return
        ptr = segment_vram + offset
        struct.pack_into(">IhH", seg, desc, ptr, count, 0)
        for k, kf in enumerate(keyframes):
            struct.pack_into(">6hH", seg, offset + k * mod.KEYFRAME_SIZE, *kf)

    kfs0 = [[-32768, 32767, -1, 1, -2, 2, 0xFFFF],
            [123, -123, 0, 32767, -32768, 1, 0]]
    kfs3 = [[7, -7, 0, 0, 0, 0, 1]]
    kfs4 = [[1, 2, 3, 4, 5, 6, 7], [8, 9, 10, 11, 12, 13, 14]]
    put_track(0, 0x00, 2, kfs0)
    put_track(1, None, 0, [])
    put_track(2, 0x00, 2, kfs0)      # exact-share of track 0 is allowed
    put_track(3, 0x40, 1, kfs3)
    put_track(4, 0x300, 2, kfs4)
    for index in range(5, 10):
        put_track(index, None, 0, [])
    return bytes(seg), {
        "leading": leading,
        "used_end": 0x31C,
        "tracks": [
            {"pointer": segment_vram, "offset": 0, "count": 2, "keyframes": kfs0},
            {"pointer": 0, "offset": None, "count": 0, "keyframes": None},
            {"pointer": segment_vram, "offset": 0, "count": 2, "keyframes": kfs0},
            {"pointer": segment_vram + 0x40, "offset": 0x40, "count": 1,
             "keyframes": kfs3},
            {"pointer": segment_vram + 0x300, "offset": 0x300, "count": 2,
             "keyframes": kfs4},
            {"pointer": 0, "offset": None, "count": 0, "keyframes": None},
            {"pointer": 0, "offset": None, "count": 0, "keyframes": None},
            {"pointer": 0, "offset": None, "count": 0, "keyframes": None},
            {"pointer": 0, "offset": None, "count": 0, "keyframes": None},
            {"pointer": 0, "offset": None, "count": 0, "keyframes": None},
        ],
    }


def make_synthetic_clip(index, segment_hex, rig_symbol, source_kind, leading,
                        tracks, bank, bank_vram, data_end=None, rig_offset=0x20):
    rom_start = int(segment_hex, 16)
    used = rig_offset + 0x54
    for track in tracks:
        if track["count"] > 0:
            used = max(used, track["offset"] + track["count"] * 14)
    if data_end is None:
        data_end = (used + 15) & ~15
    segment_size = data_end
    return {
        "index": index,
        "segment_symbol": "_" + segment_hex,
        "rom_start": rom_start,
        "rom_end": rom_start + segment_size,
        "segment_size": segment_size,
        "vram": bank_vram,
        "rig_symbol": rig_symbol,
        "rig_rom": rom_start + rig_offset,
        "rig_vram": bank_vram + rig_offset,
        "rig_offset": rig_offset,
        "bank": bank,
        "bank_vram": bank_vram,
        "source_kind": source_kind,
        "leading": leading,
        "tracks": tracks,
        "used_end": used if used <= data_end else data_end,
        "data_end": data_end,
    }


def make_track(pointer, offset, count, keyframes):
    return {"pointer": pointer, "offset": offset, "count": count,
            "keyframes": keyframes}


def make_synthetic_dan_model():
    base = 0x803FDEC0
    share = [[-32768, 32767, -1, 1, -2, 2, 65535]]
    other = [[10, -10, 20, -20, 30, -30, 0]]
    null = make_track(0, None, 0, None)
    control_tracks = [make_track(0, None, 0, None) for _ in range(10)]
    control = make_synthetic_clip(
        0, "7D1AD0", "D_803FF2E8_7D2EF8", "c_control", 0,
        control_tracks, 0, base, data_end=0xE0)
    raw_tracks = [
        make_track(base + 0x40, 0x40, 1, share),
        make_track(base + 0x40, 0x40, 1, share),
        null,
        make_track(base + 0x60, 0x60, 1, other),
    ] + [null for _ in range(6)]
    raw_clip = make_synthetic_clip(
        2, "7D3360", "D_803FDEE0_7D3380", "raw", 3,
        raw_tracks, 0, base)
    return {
        "clips": [control, raw_clip],
        "banks": [
            {"index": 0, "vram": 0x803FDEC0, "capacity": 0x1480,
             "clips": [0, 2]},
        ],
    }


class DanSyntheticLayoutTest(unittest.TestCase):
    def setUp(self):
        self.mod = load_tool("gen_dan_data_synthetic", "gen_dan_data.py")

    def require_mod(self):
        self.assertIsNotNone(self.mod, "gen_dan_data.py must exist")
        return self.mod

    def assert_layout_error(self, segment, base, rig_offset, clip_index,
                            expected_offset):
        mod = self.require_mod()
        parse = require_attr(self, mod, "parse_n64_animation",
                             "gen_dan_data.py")
        with self.assertRaises(mod.DanLayoutError) as ctx:
            parse(segment, base, rig_offset, clip_index)
        err = ctx.exception
        self.assertIsInstance(err.clip, int)
        self.assertIsInstance(err.offset, int)
        self.assertEqual(err.clip, clip_index)
        self.assertEqual(err.offset, expected_offset)
        message = str(err)
        self.assertIn(f"clip={clip_index}", message)
        self.assertTrue(
            re.search(rf"offset=0x0*{expected_offset:X}\b", message, re.I),
            f"message missing offset: {message!r}",
        )

    def test_constants_and_layout_error_base(self):
        mod = self.require_mod()
        self.assertEqual(mod.CLIP_COUNT, 33)
        self.assertEqual(mod.TRACK_COUNT, 10)
        self.assertEqual(mod.RIG_HEADER_BYTES, 0x54)
        self.assertEqual(mod.DESCRIPTOR_OFFSET, 4)
        self.assertEqual(mod.DESCRIPTOR_SIZE, 8)
        self.assertEqual(mod.KEYFRAME_SIZE, 14)
        self.assertTrue(issubclass(mod.DanLayoutError, ValueError))

    def test_valid_synthetic_clip_with_negative_leading_extremes_share_and_null(self):
        mod = self.require_mod()
        parse = require_attr(self, mod, "parse_n64_animation",
                             "gen_dan_data.py")
        base = 0x803FDEC0
        rig = 0x200
        segment, expected = make_dan_segment(mod, leading=-2,
                                              segment_vram=base, rig_offset=rig)
        parsed = parse(segment, base, rig, 7)
        self.assertEqual(parsed["leading"], -2)
        self.assertEqual(len(parsed["tracks"]), 10)
        self.assertEqual(parsed["used_end"], expected["used_end"])
        for index, (got, want) in enumerate(zip(parsed["tracks"],
                                                expected["tracks"])):
            with self.subTest(track=index):
                self.assertEqual(got["pointer"], want["pointer"])
                self.assertEqual(got["offset"], want["offset"])
                self.assertEqual(got["count"], want["count"])
                self.assertEqual(got["keyframes"], want["keyframes"])
        # Nonzero-base pointer translation is segment-relative, not absolute.
        self.assertEqual(parsed["tracks"][0]["offset"], 0)
        self.assertEqual(parsed["tracks"][4]["pointer"], base + 0x300)
        self.assertEqual(parsed["tracks"][4]["offset"], 0x300)
        # Signed s16 extremes and unsigned duration survive.
        self.assertEqual(parsed["tracks"][0]["keyframes"][0],
                         [-32768, 32767, -1, 1, -2, 2, 65535])
        # Null track has no keyframes and pointer 0.
        null_track = parsed["tracks"][1]
        self.assertEqual(null_track["pointer"], 0)
        self.assertIsNone(null_track["offset"])
        self.assertEqual(null_track["count"], 0)
        self.assertIsNone(null_track["keyframes"])
        # Exact identical range sharing is accepted, both entries share offset.
        self.assertEqual(parsed["tracks"][2]["offset"], 0)
        self.assertEqual(parsed["tracks"][2]["count"], 2)
        self.assertEqual(parsed["tracks"][2]["keyframes"],
                         parsed["tracks"][0]["keyframes"])

    def test_rejects_truncated_rig_and_padding(self):
        mod = self.require_mod()
        base = 0x803FDEC0
        rig = 0x200
        valid, _ = make_dan_segment(mod, segment_vram=base, rig_offset=rig)
        clip = 5

        self.assert_layout_error(valid[:rig + 0x40], base, rig, clip, rig)

        seg = bytearray(valid)
        seg[rig + 2] = 0x01
        self.assert_layout_error(bytes(seg), base, rig, clip, rig + 2)

        seg = bytearray(valid)
        desc = rig + mod.DESCRIPTOR_OFFSET + 3 * mod.DESCRIPTOR_SIZE
        seg[desc + 6] = 0x01
        self.assert_layout_error(bytes(seg), base, rig, clip, desc + 6)

    def test_rejects_negative_count_and_null_nonnull_mismatch(self):
        mod = self.require_mod()
        base = 0x803FDEC0
        rig = 0x200
        valid, _ = make_dan_segment(mod, segment_vram=base, rig_offset=rig)
        clip = 6

        seg = bytearray(valid)
        desc = rig + mod.DESCRIPTOR_OFFSET + 2 * mod.DESCRIPTOR_SIZE
        struct.pack_into(">h", seg, desc + 4, -1)
        self.assert_layout_error(bytes(seg), base, rig, clip, desc + 4)

        # Null pointer with count > 0.
        seg = bytearray(valid)
        desc = rig + mod.DESCRIPTOR_OFFSET + 1 * mod.DESCRIPTOR_SIZE
        struct.pack_into(">h", seg, desc + 4, 1)
        self.assert_layout_error(bytes(seg), base, rig, clip, desc)

        # Non-null pointer with count == 0.
        seg = bytearray(valid)
        desc = rig + mod.DESCRIPTOR_OFFSET
        struct.pack_into(">h", seg, desc + 4, 0)
        self.assert_layout_error(bytes(seg), base, rig, clip, desc)

    def test_rejects_pointer_errors(self):
        mod = self.require_mod()
        base = 0x803FDEC0
        rig = 0x200
        size = 0x400
        valid, _ = make_dan_segment(mod, segment_vram=base, rig_offset=rig,
                                    size=size)
        clip = 8

        # Odd pointer on track 0.
        seg = bytearray(valid)
        desc = rig + mod.DESCRIPTOR_OFFSET
        struct.pack_into(">I", seg, desc, base + 1)
        self.assert_layout_error(bytes(seg), base, rig, clip, desc)

        # Pointer below the segment on track 3.
        seg = bytearray(valid)
        desc3 = rig + mod.DESCRIPTOR_OFFSET + 3 * mod.DESCRIPTOR_SIZE
        struct.pack_into(">I", seg, desc3, base - 0x10)
        self.assert_layout_error(bytes(seg), base, rig, clip, desc3)

        # Pointer past the segment end on track 3.
        seg = bytearray(valid)
        struct.pack_into(">I", seg, desc3, base + size + 0x10)
        self.assert_layout_error(bytes(seg), base, rig, clip, desc3)

        # Overflowing pointer value on track 4.
        seg = bytearray(valid)
        desc4 = rig + mod.DESCRIPTOR_OFFSET + 4 * mod.DESCRIPTOR_SIZE
        struct.pack_into(">I", seg, desc4, 0xFFFFFFFE)
        self.assert_layout_error(bytes(seg), base, rig, clip, desc4)

    def test_rejects_keyframe_bounds_header_overlap_and_partial_overlap(self):
        mod = self.require_mod()
        base = 0x803FDEC0
        rig = 0x200
        size = 0x400
        valid, _ = make_dan_segment(mod, segment_vram=base, rig_offset=rig,
                                    size=size)
        clip = 9
        desc5 = rig + mod.DESCRIPTOR_OFFSET + 5 * mod.DESCRIPTOR_SIZE

        # Range extends past the segment end (0x3F0 + 2*14 = 0x40C > 0x400).
        seg = bytearray(valid)
        struct.pack_into(">IhH", seg, desc5, base + 0x3F0, 2, 0)
        self.assert_layout_error(bytes(seg), base, rig, clip, 0x3F0)

        # Keyframe range overlaps the rig header [rig, rig+0x54).
        seg = bytearray(valid)
        struct.pack_into(">IhH", seg, desc5, base + rig, 1, 0)
        self.assert_layout_error(bytes(seg), base, rig, clip, rig)

        # Track 4 starts at the same offset as track 3 but different count:
        # partial overlap must be rejected (exact same offset+count is allowed).
        seg = bytearray(valid)
        desc4 = rig + mod.DESCRIPTOR_OFFSET + 4 * mod.DESCRIPTOR_SIZE
        struct.pack_into(">IhH", seg, desc4, base + 0x40, 2, 0)
        self.assert_layout_error(bytes(seg), base, rig, clip, 0x40)


class DanControlSourceTest(unittest.TestCase):
    def setUp(self):
        self.mod = load_tool("gen_dan_data_control", "gen_dan_data.py")

    def require_mod(self):
        self.assertIsNotNone(self.mod, "gen_dan_data.py must exist")
        return self.mod

    @staticmethod
    def make_control_text():
        arrays = []
        pairs = []
        for index in range(10):
            name = f"D_803F{0x8000 + index:04X}_7D{0x1000 + index:04X}"
            if index == 0:
                body = "    0xFFF0, 0x8000, 0x7FFF, 0xFFFF, 0x0001, 0xFFFE, 0xFFFF,\n"
            else:
                body = ("    0x0000, 0x0001, 0x0002, 0x0003, 0x0004, "
                        "0x0005, 0x0006,\n")
            arrays.append(f"RigKeyframe {name}[] = {{\n{body}}};\n")
            pairs.append(f"    {name}, 0x0001,")
        anim = ("RigAnimation D_803F9000_7D2000 = {\n"
                "    0x44,\n" + "\n".join(pairs) + "\n};\n")
        return '#include <ultra64.h>\n#include "common.h"\n\n' + \
            "\n".join(arrays) + "\n" + anim

    def test_parse_control_c_synthetic_signed_and_length_checks(self):
        mod = self.require_mod()
        parse = require_attr(self, mod, "parse_control_c", "gen_dan_data.py")
        text = self.make_control_text()
        with tempfile.TemporaryDirectory() as td:
            path = Path(td) / "control.c"
            path.write_text(text, encoding="utf-8", newline="\n")
            parsed = parse(path)
            self.assertEqual(parsed["leading"], 0x44)
            self.assertEqual(parsed["leading"], 68)
            self.assertEqual(len(parsed["tracks"]), 10)
            for index, track in enumerate(parsed["tracks"]):
                self.assertEqual(track["count"], 1)
                self.assertEqual(len(track["keyframes"]), 1)
            self.assertEqual(
                parsed["tracks"][0]["keyframes"][0],
                [-16, -32768, 32767, -1, 1, -2, 65535],
            )
            self.assertEqual(parsed["tracks"][1]["keyframes"][0],
                             [0, 1, 2, 3, 4, 5, 6])

            # Count disagrees with the referenced array length.
            bad_count = text.replace("D_803F8002_7D1002, 0x0001,",
                                     "D_803F8002_7D1002, 0x0002,", 1)
            path.write_text(bad_count, encoding="utf-8", newline="\n")
            with self.assertRaises(ValueError):
                parse(path)

            # Array values are not a whole number of 7-field keyframes.
            bad_array = text.replace(
                "    0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006,\n",
                "    0x0000, 0x0001, 0x0002, 0x0003, 0x0004, 0x0005,\n", 1)
            self.assertNotEqual(bad_array, text)
            path.write_text(bad_array, encoding="utf-8", newline="\n")
            with self.assertRaises(ValueError):
                parse(path)

    def test_parse_control_c_pinned_7d_controls_and_drift_rejection(self):
        mod = self.require_mod()
        parse = require_attr(self, mod, "parse_control_c", "gen_dan_data.py")
        p0 = PIN / "src.us" / "data" / "7D1AD0.c"
        p1 = PIN / "src.us" / "data" / "7D2F50.c"
        if not (p0.is_file() and p1.is_file()):
            self.skipTest("pinned control C sources not present")
        r0 = parse(str(p0))
        r1 = parse(str(p1))
        self.assertEqual(r0["leading"], 10)
        self.assertEqual(r1["leading"], 0x44)
        self.assertEqual(r1["leading"], 68)
        self.assertEqual(len(r0["tracks"]), 10)
        self.assertEqual(len(r1["tracks"]), 10)
        self.assertEqual(sum(t["count"] for t in r0["tracks"]), 10)
        self.assertEqual(sum(t["count"] for t in r1["tracks"]), 68)
        for result in (r0, r1):
            for track in result["tracks"]:
                self.assertEqual(len(track["keyframes"]), track["count"])
                for keyframe in track["keyframes"]:
                    self.assertEqual(len(keyframe), 7)
        self.assertEqual(r0["tracks"][0]["keyframes"][0],
                         [0, 0, 0, 0, 0, 0, 1])
        self.assertEqual(r1["tracks"][0]["keyframes"][0],
                         [0, 0, 0, 0, 0, 0, 0])

        original = p0.read_text(encoding="utf-8", errors="replace")
        edited = original.replace(
            "    D_803FF248_7D2E58, 0x0001,",
            "    D_803FF248_7D2E58, 0x0002,", 1)
        self.assertNotEqual(edited, original)
        with tempfile.TemporaryDirectory() as td:
            path = Path(td) / "7D1AD0_drift.c"
            path.write_text(edited, encoding="utf-8", newline="\n")
            with self.assertRaises(ValueError):
                parse(path)


class DanEmitSyntheticTest(unittest.TestCase):
    def setUp(self):
        self.mod = load_tool("gen_dan_data_emit_synth", "gen_dan_data.py")

    def require_mod(self):
        self.assertIsNotNone(self.mod, "gen_dan_data.py must exist")
        return self.mod

    def test_emit_dan_c_only_raw_clips_null_tracks_sharing_and_signed_extremes(self):
        mod = self.require_mod()
        emit = require_attr(self, mod, "emit_dan_c", "gen_dan_data.py")
        model = make_synthetic_dan_model()
        source = emit(model)
        self.assertEqual(source, emit(model))
        self.assertIn("#include <ultra64.h>", source)
        self.assertIn('#include "common.h"', source)
        self.assertRegex(source, r"_Static_assert\s*\(\s*sizeof\s*\(\s*RigKeyframe\s*\)\s*==\s*14")
        self.assertRegex(
            source,
            r"_Static_assert\s*\(\s*offsetof\s*\(\s*RigAnimation\s*,\s*boneTrack\s*\)\s*==\s*8",
        )
        self.assertRegex(source, r"_Static_assert\s*\(\s*sizeof\s*\(\s*BoneTrack\s*\)\s*==\s*16")
        self.assertNotIn("struct107", source)
        self.assertNotIn("D_803FF2E8_7D2EF8", source)

        raw_symbol = "D_803FDEE0_7D3380"
        tokens = extract_rig_animation_tokens(source, raw_symbol)
        self.assertIsNotNone(tokens, "raw RigAnimation scalar definition missing")
        self.assertEqual(len(tokens), 21)
        self.assertEqual(parse_c_int(tokens[0]), 3)
        # Track 0 and track 1 share the same range -> same array identifier.
        self.assertRegex(tokens[1], r"^[A-Za-z_]\w*$")
        self.assertEqual(tokens[1], tokens[3])
        self.assertEqual(parse_c_int(tokens[2]), 1)
        self.assertEqual(parse_c_int(tokens[4]), 1)
        # Null track emits literal 0, 0 pair.
        self.assertEqual(tokens[5], "0")
        self.assertEqual(tokens[6], "0")
        # Track 3 is its own array.
        self.assertRegex(tokens[7], r"^[A-Za-z_]\w*$")
        self.assertNotEqual(tokens[7], tokens[1])
        self.assertEqual(parse_c_int(tokens[8]), 1)
        for track in range(4, 10):
            self.assertEqual(tokens[1 + 2 * track], "0")
            self.assertEqual(tokens[2 + 2 * track], "0")

        array_defs = re.findall(
            r"RigKeyframe\s+([A-Za-z_]\w*)\s*\[[^\]]*\]\s*=\s*\{", source)
        self.assertEqual(len(array_defs), 2)
        self.assertEqual(set(array_defs), {tokens[1], tokens[7]})
        shared_values = extract_rig_array_values(source, tokens[1])
        self.assertEqual(shared_values,
                         [-32768, 32767, -1, 1, -2, 2, 65535])
        self.assertIn("-32768", source)
        other_values = extract_rig_array_values(source, tokens[7])
        self.assertEqual(other_values, [10, -10, 20, -20, 30, -30, 0])

    def test_emit_dan_ram_s_banks_and_aliases_from_model(self):
        mod = self.require_mod()
        emit = require_attr(self, mod, "emit_dan_ram_s", "gen_dan_data.py")
        base = 0x803FDEC0
        null = make_track(0, None, 0, None)
        clip0 = make_synthetic_clip(
            0, "7D1111", "D_803FDEE0_7D1131", "raw", 0,
            [null] * 10, 0, base, data_end=0xE0)
        clip23 = make_synthetic_clip(
            23, "7D2222", "D_803FF360_7D2242", "raw", 0,
            [null] * 10, 1, 0x803FF340, data_end=0x410)
        model = {
            "clips": [clip0, clip23],
            "banks": [
                {"index": 0, "vram": base, "capacity": 0x1480, "clips": [0]},
                {"index": 1, "vram": 0x803FF340, "capacity": 0x900, "clips": [23]},
            ],
        }
        text = emit(model)
        self.assertEqual(text, emit(model))
        self.assertIn('.section .bss.sssvnx_dan_banks,"aw",%nobits', text)
        self.assertRegex(text, r"(?m)^\s*\.balign\s+16\s*$")
        for bank, size in ((0, 0x1480), (1, 0x900)):
            self.assertRegex(text, rf"(?m)^\s*\.globl\s+sssvnx_dan_bank_{bank}\s*$")
            self.assertRegex(text, rf"(?m)^\s*sssvnx_dan_bank_{bank}:\s*$")
            self.assertRegex(
                text,
                rf"(?m)^\s*\.zero\s+(?:0x{size:X}|{size})\s*$",
            )
        set_lines = {}
        for line in text.splitlines():
            match = re.match(r"^\s*\.set\s+([A-Za-z_]\w*)\s*,\s*(.+?)\s*$", line)
            if match:
                set_lines[match.group(1)] = match.group(2).strip()
        self.assertEqual(set_lines.get("__7D1111SegmentStart"),
                         "sssvnx_dan_bank_0")
        self.assertEqual(set_lines.get("__7D2222SegmentStart"),
                         "sssvnx_dan_bank_1")
        self.assertRegex(set_lines.get("__7D1111SegmentDataEnd", ""),
                         r"^sssvnx_dan_bank_0\s*\+\s*(?:0xE0|224)$")
        self.assertRegex(set_lines.get("__7D2222SegmentDataEnd", ""),
                         r"^sssvnx_dan_bank_1\s*\+\s*(?:0x410|1040)$")
        for alias in ("__7D1111SegmentStart", "__7D1111SegmentDataEnd",
                      "__7D2222SegmentStart", "__7D2222SegmentDataEnd"):
            self.assertRegex(text, rf"(?m)^\s*\.globl\s+{alias}\s*$")
            self.assertRegex(text, rf"(?m)^\s*\.type\s+{alias}\s*,\s*%object\s*$")
            self.assertRegex(text, rf"(?m)^\s*\.size\s+{alias}\s*,\s*0\s*$")
        self.assertNotRegex(text, r"0x803[0-9A-Fa-f]{5}")


def parse_pinned_word_asm(path: Path, expected_rom_start: int,
                          expected_vram: int, expected_len: int) -> bytes:
    raw = bytearray()
    pattern = re.compile(
        r"^\s*/\*\s*([0-9A-Fa-f]{6})\s+([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})\s*\*/\s*"
        r"\.word\s+(\S+)\s*$")
    word_lines = 0
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if ".word" in line:
            word_lines += 1
        match = pattern.match(line)
        if not match:
            continue
        rom_addr = int(match.group(1), 16)
        vram = int(match.group(2), 16)
        value = int(match.group(3), 16)
        if rom_addr != expected_rom_start + len(raw):
            raise AssertionError(
                f"{path.name}: ROM offset {rom_addr:#x} != "
                f"{expected_rom_start + len(raw):#x}")
        if vram != expected_vram + len(raw):
            raise AssertionError(
                f"{path.name}: VRAM {vram:#x} != {expected_vram + len(raw):#x}")
        raw.extend(value.to_bytes(4, "big"))
    if word_lines != len(raw) // 4:
        raise AssertionError(f"{path.name}: unparsed .word lines")
    if len(raw) != expected_len:
        raise AssertionError(
            f"{path.name}: decoded {len(raw)} bytes, expected {expected_len}")
    return bytes(raw)


def independent_decode_animation(segment: bytes, segment_vram: int, rig_offset: int):
    leading = struct.unpack_from(">h", segment, rig_offset)[0]
    tracks = []
    used_end = rig_offset + 0x54
    for index in range(10):
        desc = rig_offset + 4 + index * 8
        pointer = struct.unpack_from(">I", segment, desc)[0]
        count = struct.unpack_from(">h", segment, desc + 4)[0]
        if pointer == 0:
            tracks.append({"pointer": 0, "offset": None, "count": 0,
                           "keyframes": None})
            continue
        offset = pointer - segment_vram
        keyframes = []
        for k in range(count):
            values = struct.unpack_from(">6hH", segment,
                                        offset + k * 14)
            keyframes.append(list(values))
        used_end = max(used_end, offset + count * 14)
        tracks.append({"pointer": pointer, "offset": offset, "count": count,
                       "keyframes": keyframes})
    return {"leading": leading, "tracks": tracks, "used_end": used_end}


class DanRealDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.mod = load_tool("gen_dan_data_real", "gen_dan_data.py")
        cls.tmp = None
        cls.table_path = None
        cls.table = None
        cls.model = None
        cls.rom = None
        cls.skip_reason = None
        cls.setup_error = None
        if cls.mod is None:
            return
        required = [
            PIN / "sssv.us.yaml", PIN / "sssv.us.ld",
            PIN / "symbol_addrs.us.txt",
            PIN / "src.us" / "sssv" / "dan.h",
            PIN / "src.us" / "sssv" / "dan.c",
            PIN / "src.us" / "data" / "7D1AD0.c",
            PIN / "src.us" / "data" / "7D2F50.c",
            ROM,
        ]
        missing = [str(p) for p in required if not p.is_file()]
        if missing:
            cls.skip_reason = "pinned source/ROM missing: " + ", ".join(missing)
            return
        cls.tmp = tempfile.TemporaryDirectory()
        out_dir = Path(cls.tmp.name) / "rom_stage"
        proc = subprocess.run(
            [sys.executable, str(TOOLS / "gen_rom_segments.py"),
             "--sssv", str(PIN), "--rom", str(ROM),
             "--out-dir", str(out_dir), "--all-images"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            timeout=180,
        )
        if proc.returncode != 0:
            cls.setup_error = (
                f"gen_rom_segments failed rc={proc.returncode}: {proc.stderr}")
            return
        cls.table_path = out_dir / "rom_assets.json"
        if not cls.table_path.is_file():
            cls.setup_error = "gen_rom_segments did not write rom_assets.json"
            return
        cls.table = json.loads(cls.table_path.read_text(encoding="utf-8"))
        cls.rom = ROM.read_bytes()
        try:
            cls.model = cls.mod.build_clips(str(PIN), str(ROM), str(cls.table_path))
        except Exception as exc:  # pragma: no cover - surfaced per test
            cls.setup_error = f"build_clips raised {type(exc).__name__}: {exc}"
            cls.model = None

    @classmethod
    def tearDownClass(cls):
        if cls.tmp is not None:
            cls.tmp.cleanup()

    def require_model(self):
        self.assertIsNotNone(self.mod, "gen_dan_data.py must exist (new module)")
        if self.skip_reason:
            self.skipTest(self.skip_reason)
        self.assertIsNone(self.setup_error, self.setup_error)
        self.assertIsNotNone(self.model, "build_clips returned no model")
        return self.mod, self.model

    def test_build_clips_shape_banks_consistency_and_null_tracks(self):
        mod, model = self.require_model()
        self.assertIsInstance(model, dict)
        self.assertIn("clips", model)
        self.assertIn("banks", model)
        clips = model["clips"]
        banks = model["banks"]
        self.assertIsInstance(clips, list)
        self.assertEqual(len(clips), 33)
        self.assertEqual(len(banks), 2)
        self.assertEqual(banks[0]["index"], 0)
        self.assertEqual(banks[0]["vram"], 0x803FDEC0)
        self.assertEqual(banks[0]["capacity"], 0x1480)
        self.assertEqual(list(banks[0]["clips"]), list(range(23)))
        self.assertEqual(banks[1]["index"], 1)
        self.assertEqual(banks[1]["vram"], 0x803FF340)
        self.assertEqual(banks[1]["capacity"], 0x840)
        self.assertEqual(list(banks[1]["clips"]), list(range(23, 33)))

        table_segments = {s["symbol"]: s for s in self.table["segments"]}
        required_fields = (
            "index", "segment_symbol", "rom_start", "rom_end", "segment_size",
            "vram", "rig_symbol", "rig_rom", "rig_vram", "rig_offset",
            "bank_vram", "source_kind", "leading", "tracks", "used_end",
            "data_end",
        )
        for index, clip in enumerate(clips):
            with self.subTest(clip=index):
                for key in required_fields:
                    self.assertIn(key, clip)
                self.assertEqual(clip["index"], index)
                expected_vram = 0x803FDEC0 if index <= 22 else 0x803FF340
                self.assertEqual(clip["vram"], expected_vram)
                self.assertEqual(clip["bank_vram"], expected_vram)
                self.assertEqual(clip["segment_symbol"],
                                 f"_{clip['rom_start']:06X}")
                self.assertIn(clip["segment_symbol"], table_segments)
                seg_row = table_segments[clip["segment_symbol"]]
                self.assertEqual(clip["rom_start"], seg_row["start"])
                self.assertEqual(clip["rom_end"], seg_row["end"])
                self.assertEqual(clip["vram"], seg_row["vram"])
                self.assertEqual(clip["segment_size"],
                                 clip["rom_end"] - clip["rom_start"])
                self.assertEqual(clip["rig_symbol"],
                                 f"D_{clip['rig_vram']:08X}_{clip['rig_rom']:06X}")
                self.assertEqual(clip["rig_offset"],
                                 clip["rig_rom"] - clip["rom_start"])
                self.assertEqual(clip["rig_offset"],
                                 clip["rig_vram"] - clip["vram"])
                self.assertGreaterEqual(clip["rig_offset"], 0)
                self.assertLess(clip["rig_offset"] + 0x54,
                                clip["segment_size"] + 1)
                expected_kind = "c_control" if index < 2 else "raw"
                self.assertEqual(clip["source_kind"], expected_kind)
                tracks = clip["tracks"]
                self.assertEqual(len(tracks), 10)
                total_counts = 0
                expected_used = clip["rig_offset"] + 0x54
                for track_index, track in enumerate(tracks):
                    for key in ("pointer", "offset", "count", "keyframes"):
                        self.assertIn(key, track)
                    count = track["count"]
                    self.assertGreaterEqual(count, 0)
                    total_counts += count
                    if count == 0:
                        self.assertEqual(track["pointer"], 0)
                        self.assertIsNone(track["offset"])
                        self.assertIsNone(track["keyframes"])
                    else:
                        self.assertNotEqual(track["pointer"], 0)
                        self.assertEqual(track["pointer"],
                                         clip["vram"] + track["offset"])
                        self.assertEqual(len(track["keyframes"]), count)
                        for keyframe in track["keyframes"]:
                            self.assertEqual(len(keyframe), 7)
                            for value in keyframe[:6]:
                                self.assertTrue(-32768 <= value <= 32767)
                            self.assertTrue(0 <= keyframe[6] <= 65535)
                        expected_used = max(
                            expected_used,
                            track["offset"] + count * 14,
                        )
                self.assertEqual(clip["leading"], total_counts)
                self.assertEqual(clip["used_end"], expected_used)
                aligned = (expected_used + 15) & ~15
                self.assertEqual(clip["data_end"], aligned)
                self.assertEqual(clip["data_end"], clip["segment_size"])
                raw = self.rom[clip["rom_start"]:clip["rom_end"]]
                self.assertEqual(len(raw), clip["segment_size"])
                self.assertFalse(any(raw[expected_used:]),
                                 "trailing bytes after used_end must be zero")

        clip13 = clips[13]
        clip21 = clips[21]
        self.assertEqual(clip13["rig_vram"], 0x803FE52C)
        self.assertEqual(clip21["rig_vram"], 0x803FE52C)
        self.assertEqual(clip13["rig_symbol"], "D_803FE52C_7D6DDC")
        self.assertEqual(clip21["rig_symbol"], "D_803FE52C_7D9ECC")
        self.assertEqual(clip13["rig_rom"], 0x7D6DDC)
        self.assertEqual(clip21["rig_rom"], 0x7D9ECC)
        self.assertEqual(clip13["segment_symbol"], "_7D6770")
        self.assertEqual(clip21["segment_symbol"], "_7D9860")
        self.assertNotEqual(
            [t["keyframes"] for t in clip13["tracks"]],
            [t["keyframes"] for t in clip21["tracks"]],
        )

        null = clips[9]["tracks"][8]
        self.assertEqual(null["count"], 0)
        self.assertEqual(null["pointer"], 0)
        self.assertIsNone(null["offset"])
        self.assertIsNone(null["keyframes"])
        self.assertTrue(any(track["count"] == 0
                            for clip in clips for track in clip["tracks"]))

    def test_build_clips_controls_match_pinned_control_sources(self):
        mod, model = self.require_model()
        parse_control = require_attr(self, mod, "parse_control_c",
                                     "gen_dan_data.py")
        controls = [
            (0, PIN / "src.us" / "data" / "7D1AD0.c"),
            (1, PIN / "src.us" / "data" / "7D2F50.c"),
        ]
        for index, path in controls:
            source = parse_control(str(path))
            clip = model["clips"][index]
            with self.subTest(clip=index):
                self.assertEqual(clip["source_kind"], "c_control")
                self.assertEqual(clip["leading"], source["leading"])
                self.assertEqual(len(clip["tracks"]), 10)
                self.assertEqual(len(source["tracks"]), 10)
                for track_index, (track, expected) in enumerate(
                        zip(clip["tracks"], source["tracks"])):
                    with self.subTest(clip=index, track=track_index):
                        self.assertEqual(track["count"], expected["count"])
                        self.assertEqual(track["keyframes"],
                                         expected["keyframes"])
        for index in range(2, 33):
            self.assertEqual(model["clips"][index]["source_kind"], "raw")

    def test_build_clips_raw_clips_match_pinned_asm_and_rom(self):
        mod, model = self.require_model()
        for index in range(2, 33):
            clip = model["clips"][index]
            asm_name = clip["segment_symbol"].lstrip("_") + ".data.s"
            asm_path = PIN / "asm" / "data" / asm_name
            with self.subTest(clip=index, asm=asm_name):
                self.assertTrue(asm_path.is_file(), f"missing {asm_path}")
                raw = parse_pinned_word_asm(
                    asm_path, clip["rom_start"], clip["vram"],
                    clip["segment_size"])
                rom_bytes = self.rom[clip["rom_start"]:clip["rom_end"]]
                self.assertEqual(raw, rom_bytes)
                independent = independent_decode_animation(
                    raw, clip["vram"], clip["rig_offset"])
                self.assertEqual(clip["leading"], independent["leading"])
                self.assertEqual(clip["used_end"], independent["used_end"])
                self.assertEqual(len(clip["tracks"]), 10)
                for track_index, (got, want) in enumerate(
                        zip(clip["tracks"], independent["tracks"])):
                    with self.subTest(clip=index, track=track_index):
                        self.assertEqual(got["pointer"], want["pointer"])
                        self.assertEqual(got["offset"], want["offset"])
                        self.assertEqual(got["count"], want["count"])
                        self.assertEqual(got["keyframes"], want["keyframes"])

    def test_emit_dan_c_real_model_31_definitions_and_determinism(self):
        mod, model = self.require_model()
        emit = require_attr(self, mod, "emit_dan_c", "gen_dan_data.py")
        source = emit(model)
        self.assertEqual(source, emit(model))
        self.assertIn("#include <ultra64.h>", source)
        self.assertIn('#include "common.h"', source)
        self.assertRegex(source, r"_Static_assert\s*\(\s*sizeof\s*\(\s*RigKeyframe\s*\)\s*==\s*14")
        self.assertRegex(
            source,
            r"_Static_assert\s*\(\s*offsetof\s*\(\s*RigAnimation\s*,\s*boneTrack\s*\)\s*==\s*8",
        )
        self.assertRegex(source, r"_Static_assert\s*\(\s*sizeof\s*\(\s*BoneTrack\s*\)\s*==\s*16")
        self.assertNotIn("struct107", source)
        self.assertNotIn("D_803FF2E8_7D2EF8", source)
        self.assertNotIn("D_803FE27C_7D330C", source)
        definitions = re.findall(
            r"RigAnimation\s+(D_[A-Za-z0-9_]+)\s*=\s*", source)
        self.assertEqual(len(definitions), 31)
        raw_clips = model["clips"][2:]
        self.assertEqual(set(definitions), {c["rig_symbol"] for c in raw_clips})

        expected_unique_ranges = 0
        for clip in raw_clips:
            with self.subTest(clip=clip["index"]):
                tokens = extract_rig_animation_tokens(source, clip["rig_symbol"])
                self.assertIsNotNone(tokens)
                self.assertEqual(len(tokens), 21)
                self.assertEqual(parse_c_int(tokens[0]), clip["leading"])
                unique_ranges = set()
                for track_index, track in enumerate(clip["tracks"]):
                    ptr_tok = tokens[1 + 2 * track_index]
                    cnt_tok = tokens[2 + 2 * track_index]
                    self.assertEqual(parse_c_int(cnt_tok), track["count"])
                    if track["count"] == 0:
                        self.assertEqual(ptr_tok, "0")
                        self.assertEqual(cnt_tok, "0")
                        continue
                    self.assertRegex(ptr_tok, r"^[A-Za-z_]\w*$")
                    values = extract_rig_array_values(source, ptr_tok)
                    self.assertIsNotNone(values,
                                         f"array {ptr_tok} not defined")
                    expected_values = [
                        value for keyframe in track["keyframes"]
                        for value in keyframe
                    ]
                    self.assertEqual(values, expected_values)
                    unique_ranges.add((track["offset"], track["count"]))
                expected_unique_ranges += len(unique_ranges)
        array_defs = re.findall(
            r"RigKeyframe\s+([A-Za-z_]\w*)\s*\[[^\]]*\]\s*=\s*\{", source)
        self.assertEqual(len(array_defs), expected_unique_ranges)

    def test_emit_dan_ram_s_real_model_66_aliases_and_dan_header_identity(self):
        mod, model = self.require_model()
        emit = require_attr(self, mod, "emit_dan_ram_s", "gen_dan_data.py")
        text = emit(model)
        self.assertEqual(text, emit(model))
        self.assertIn('.section .bss.sssvnx_dan_banks,"aw",%nobits', text)
        self.assertRegex(text, r"(?m)^\s*\.balign\s+16\s*$")
        for bank, size in ((0, 0x1480), (1, 0x840)):
            self.assertRegex(text, rf"(?m)^\s*\.globl\s+sssvnx_dan_bank_{bank}\s*$")
            self.assertRegex(text, rf"(?m)^\s*sssvnx_dan_bank_{bank}:\s*$")
            self.assertRegex(
                text,
                rf"(?m)^\s*\.zero\s+(?:0x{size:X}|{size})\s*$",
            )
        set_lines = {}
        for line in text.splitlines():
            match = re.match(r"^\s*\.set\s+([A-Za-z_]\w*)\s*,\s*(.+?)\s*$", line)
            if match:
                set_lines[match.group(1)] = match.group(2).strip()
        expected_aliases = set()
        for clip in model["clips"]:
            seg = clip["segment_symbol"].lstrip("_")
            start_alias = f"__{seg}SegmentStart"
            end_alias = f"__{seg}SegmentDataEnd"
            expected_aliases.add(start_alias)
            expected_aliases.add(end_alias)
            bank = 0 if clip["index"] <= 22 else 1
            self.assertIn(start_alias, set_lines)
            self.assertEqual(set_lines[start_alias], f"sssvnx_dan_bank_{bank}",
                             start_alias)
            end_expr = set_lines.get(end_alias, "")
            match = re.match(
                r"^sssvnx_dan_bank_(\d+)\s*\+\s*(0x[0-9A-Fa-f]+|\d+)$",
                end_expr,
            )
            self.assertIsNotNone(match, f"{end_alias}: {end_expr!r}")
            self.assertEqual(int(match.group(1)), bank)
            self.assertEqual(parse_c_int(match.group(2)), clip["data_end"])
            for alias in (start_alias, end_alias):
                self.assertRegex(text, rf"(?m)^\s*\.globl\s+{alias}\s*$")
                self.assertRegex(text, rf"(?m)^\s*\.type\s+{alias}\s*,\s*%object\s*$")
                self.assertRegex(text, rf"(?m)^\s*\.size\s+{alias}\s*,\s*0\s*$")
        actual_aliases = {
            name for name in set_lines
            if name.endswith("SegmentStart") or name.endswith("SegmentDataEnd")
        }
        self.assertEqual(actual_aliases, expected_aliases)
        self.assertEqual(len(expected_aliases), 66)

        self.assertNotRegex(text, r"0x803[0-9A-Fa-f]{5}")
        self.assertNotIn(str(0x803FDEC0), text)
        self.assertNotIn(str(0x803FF340), text)

        dan_h = (PIN / "src.us" / "sssv" / "dan.h").read_text(
            encoding="utf-8", errors="replace")
        block = dan_h.split("ExtraRomData D_803B6890_7C7F40[33] = {", 1)[1]
        block = block.split("};", 1)[0]
        entries = re.findall(
            r"\{\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,?\s*\}",
            block,
        )
        self.assertEqual(len(entries), 33)
        for entry in entries:
            self.assertEqual(entry[2], entry[4],
                             "dan.h ramStart must equal ramDest symbol")
            self.assertIn(entry[2], set_lines)
            self.assertIn(entry[3], set_lines)

    def test_cli_generates_deterministic_outputs(self):
        mod, model = self.require_model()
        require_attr(self, mod, "build_clips", "gen_dan_data.py")
        with tempfile.TemporaryDirectory() as td:
            out_c1 = Path(td) / "sssvnx_dan_data_1.c"
            out_s1 = Path(td) / "sssvnx_dan_ram_1.s"
            out_c2 = Path(td) / "sssvnx_dan_data_2.c"
            out_s2 = Path(td) / "sssvnx_dan_ram_2.s"
            args = [
                TOOLS / "gen_dan_data.py",
                "--sssv", PIN,
                "--rom", ROM,
                "--table", self.table_path,
            ]
            proc1 = run_python([*args, "--out-c", out_c1, "--out-s", out_s1])
            self.assertEqual(proc1.returncode, 0,
                             f"stdout:\n{proc1.stdout}\nstderr:\n{proc1.stderr}")
            proc2 = run_python([*args, "--out-c", out_c2, "--out-s", out_s2])
            self.assertEqual(proc2.returncode, 0,
                             f"stdout:\n{proc2.stdout}\nstderr:\n{proc2.stderr}")
            self.assertTrue(out_c1.is_file())
            self.assertTrue(out_s1.is_file())
            self.assertEqual(out_c1.read_bytes(), out_c2.read_bytes())
            self.assertEqual(out_s1.read_bytes(), out_s2.read_bytes())
            c_text = out_c1.read_text(encoding="utf-8")
            s_text = out_s1.read_text(encoding="utf-8")
            self.assertEqual(
                len(re.findall(r"(?m)^RigAnimation\s+D_[A-Za-z0-9_]+\s*=", c_text)),
                31,
            )
            self.assertIn('.section .bss.sssvnx_dan_banks,"aw",%nobits', s_text)


# ---------------------------------------------------------------------------
# C. Binary asset: gen_rom_segments.py --overlay2-linked + gen_game_assets.py bin
# ---------------------------------------------------------------------------


class Overlay2BinAssetRealTest(unittest.TestCase):
    def require_real_inputs(self):
        needed = [PIN / "sssv.us.yaml", PIN / "sssv.us.ld",
                  PIN / "symbol_addrs.us.txt", ROM]
        if not all(p.is_file() for p in needed):
            self.skipTest("pinned metadata or verified ROM not present")

    def run_segments(self, out_dir, sssv=PIN, extra=()):
        return run_python([
            TOOLS / "gen_rom_segments.py",
            "--sssv", sssv,
            "--rom", ROM,
            "--out-dir", out_dir,
            "--all-images",
            *extra,
        ])

    def test_overlay2_linked_flag_adds_only_whitelisted_bin_asset(self):
        self.require_real_inputs()
        with tempfile.TemporaryDirectory() as td:
            off_dir = Path(td) / "off"
            on_dir = Path(td) / "on"
            proc_off = self.run_segments(off_dir)
            self.assertEqual(proc_off.returncode, 0, proc_off.stderr + proc_off.stdout)
            proc_on = self.run_segments(on_dir, extra=("--overlay2-linked",))
            self.assertEqual(proc_on.returncode, 0,
                             f"stdout:\n{proc_on.stdout}\nstderr:\n{proc_on.stderr}")
            off_table = json.loads((off_dir / "rom_assets.json").read_text(encoding="utf-8"))
            on_table = json.loads((on_dir / "rom_assets.json").read_text(encoding="utf-8"))
            self.assertEqual(len(on_table["assets"]), len(off_table["assets"]) + 1)
            self.assertEqual(len(on_table["segments"]), len(off_table["segments"]))
            off_bins = [a for a in off_table["assets"]
                        if a.get("type") == "bin"
                        or a.get("image_symbol") == "D_010084A0_41D70_bin"]
            self.assertEqual(off_bins, [])
            on_bins = [a for a in on_table["assets"]
                       if a.get("type") == "bin"
                       or a.get("image_symbol") == "D_010084A0_41D70_bin"]
            self.assertEqual(len(on_bins), 1)
            entry = on_bins[0]
            self.assertEqual(entry["image_symbol"], "D_010084A0_41D70_bin")
            self.assertEqual(entry["start"], 0x41D70)
            self.assertEqual(entry["end"], 0x43DA0)
            self.assertEqual(entry["type"], "bin")
            self.assertEqual(entry["path"], "D_010084A0_41D70")
            self.assertEqual(entry["segment_vram"], 0x01000000)
            self.assertEqual(entry["segment_start"], 0x398D0)
            self.assertEqual(entry["declared_size"], 0x2030)
            self.assertEqual(entry["end"] - entry["start"], 0x2030)
            off_assets = {(a["image_symbol"], a["start"]): a
                          for a in off_table["assets"]}
            on_assets = {(a["image_symbol"], a["start"]): a
                         for a in on_table["assets"]}
            for key, asset in off_assets.items():
                self.assertIn(key, on_assets)
                self.assertEqual(on_assets[key], asset)

    def test_overlay2_linked_fails_closed_on_sssv_metadata_drift(self):
        self.require_real_inputs()
        yaml_text = (PIN / "sssv.us.yaml").read_text(encoding="utf-8", errors="replace")
        ld_text = (PIN / "sssv.us.ld").read_text(encoding="utf-8", errors="replace")
        symbols_text = (PIN / "symbol_addrs.us.txt").read_text(
            encoding="utf-8", errors="replace")
        with tempfile.TemporaryDirectory() as td:
            root = Path(td) / "pin"
            root.mkdir()
            yaml_path = root / "sssv.us.yaml"
            ld_path = root / "sssv.us.ld"
            symbols_path = root / "symbol_addrs.us.txt"

            def write_pin(yaml_value=yaml_text, ld_value=ld_text,
                          symbols_value=symbols_text):
                yaml_path.write_text(yaml_value, encoding="utf-8", newline="\n")
                ld_path.write_text(ld_value, encoding="utf-8", newline="\n")
                symbols_path.write_text(symbols_value, encoding="utf-8", newline="\n")

            write_pin()
            out_base = Path(td) / "out_base"
            proc = self.run_segments(out_base, sssv=root,
                                     extra=("--overlay2-linked",))
            self.assertEqual(proc.returncode, 0,
                             f"base temp pin should pass:\n{proc.stdout}\n{proc.stderr}")

            changed_symbols = symbols_text.replace(
                "D_010084A0_41D70_bin = 0x10084A0;",
                "D_010084A0_41D70_bin = 0x10084A4;", 1)
            self.assertNotEqual(changed_symbols, symbols_text)
            changed_symbol_entry = yaml_text.replace(
                "- [0x41D70, bin, D_010084A0_41D70]",
                "- [0x41D70, bin, D_010084A0_41D71]", 1)
            self.assertNotEqual(changed_symbol_entry, yaml_text)
            missing_entry = "\n".join(
                line for line in yaml_text.splitlines()
                if "0x41D70, bin, D_010084A0_41D70" not in line) + "\n"
            self.assertNotEqual(missing_entry, yaml_text)

            cases = (
                ("symbol_addrs_value", yaml_text, ld_text, changed_symbols),
                ("yaml_symbol_changed", changed_symbol_entry, ld_text, symbols_text),
                ("yaml_entry_missing", missing_entry, ld_text, symbols_text),
            )
            for label, yaml_value, ld_value, symbols_value in cases:
                with self.subTest(case=label):
                    write_pin(yaml_value, ld_value, symbols_value)
                    out_dir = Path(td) / ("out_" + label)
                    proc = self.run_segments(out_dir, sssv=root,
                                             extra=("--overlay2-linked",))
                    self.assertNotEqual(
                        proc.returncode, 0,
                        f"expected fail-closed for {label}; "
                        f"stdout={proc.stdout}\nstderr={proc.stderr}")

    def test_real_bin_slice_matches_three_frames_and_zero_tail(self):
        if not ROM.is_file():
            self.skipTest("verified ROM not present")
        rom = ROM.read_bytes()
        data = rom[0x41D70:0x43DA0]
        self.assertEqual(len(data), 0x2030)
        frame_bytes = 1372 << 1
        self.assertEqual(frame_bytes, 0xAB8)
        self.assertEqual(3 * frame_bytes, 0x2028)
        self.assertEqual(data[3 * frame_bytes:], bytes(8))
        source = PIN / "src.us" / "overlay2_6AE5A0.c"
        if source.is_file():
            text = source.read_text(encoding="utf-8", errors="replace")
            self.assertIn("D_010084A0_41D70_bin + ((frame * 1372) << 1)", text)
            self.assertIn("D_803D3430 = D_803D3430 % 5;", text)
            self.assertIn("frame = (D_803D3430 / 2);", text)


class GenGameAssetsBinTest(unittest.TestCase):
    BIN_SYMBOL = "D_010084A0_41D70_bin"
    BIN_PATH = "D_010084A0_41D70"

    def make_workspace(self, td):
        root = Path(td)
        rom = bytearray(0x800000)
        pattern = bytes((i * 37 + 11) & 0xFF for i in range(0x2030))
        rom[0x41D70:0x43DA0] = pattern
        rom_path = root / "rom.z64"
        rom_path.write_bytes(rom)
        sssv_root = root / "sssv"
        tools_dir = sssv_root / "tools"
        tools_dir.mkdir(parents=True)
        converter = tools_dir / "image_converter.py"
        converter.write_text(
            "from pathlib import Path\n"
            "Path(__file__).with_name('converter_called.marker').write_text('called')\n"
            "raise SystemExit(99)\n",
            encoding="utf-8",
        )
        return root, rom_path, sssv_root, converter, bytes(pattern), rom

    def write_table(self, root, asset_entry, rom_bytes):
        table = {
            "rom": {"sha256": hashlib.sha256(rom_bytes).hexdigest().upper()},
            "assets": [asset_entry],
        }
        path = root / "rom_assets.json"
        path.write_text(json.dumps(table, indent=2), encoding="utf-8")
        return path

    def bin_entry(self):
        return {
            "image_symbol": self.BIN_SYMBOL,
            "start": 0x41D70,
            "end": 0x43DA0,
            "type": "bin",
            "path": self.BIN_PATH,
            "extra": [],
            "declared_size": 0x2030,
            "segment": "segment1",
            "segment_start": 0x398D0,
            "segment_vram": 0x01000000,
        }

    def invoke(self, table_path, rom_path, sssv_root, out_dir):
        return run_python([
            TOOLS / "gen_game_assets.py",
            "--table", table_path,
            "--rom", rom_path,
            "--sssv", sssv_root,
            "--out-dir", out_dir,
            "--python", "python",
        ])

    def test_gen_game_assets_whitelisted_bin_without_converter(self):
        with tempfile.TemporaryDirectory() as td:
            root, rom_path, sssv_root, converter, pattern, rom = \
                self.make_workspace(td)
            table_path = self.write_table(root, self.bin_entry(), rom)
            out_dir = root / "out"
            proc = self.invoke(table_path, rom_path, sssv_root, out_dir)
            self.assertEqual(proc.returncode, 0,
                             f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}")
            marker = converter.parent / "converter_called.marker"
            self.assertFalse(marker.exists(),
                             "bin asset must not invoke image_converter")
            blob = out_dir / "bin" / (self.BIN_SYMBOL + ".bin")
            self.assertTrue(blob.is_file())
            self.assertEqual(blob.read_bytes(), pattern)
            manifest = json.loads((out_dir / "assets.json").read_text(encoding="utf-8"))
            self.assertEqual(len(manifest["assets"]), 1)
            record = manifest["assets"][0]
            self.assertEqual(record["symbol"], self.BIN_SYMBOL)
            self.assertEqual(record["kind"], "bin")
            self.assertEqual(record["format"], "bin")
            self.assertEqual(record["rom_start"], 0x41D70)
            self.assertEqual(record["rom_end"], 0x43DA0)
            self.assertEqual(record["bytes"], 0x2030)
            self.assertEqual(record["sha256"],
                             hashlib.sha256(pattern).hexdigest().upper())
            self.assertEqual(record["vma"], 0x010084A0)
            asm = (out_dir / "sssvnx_game_assets.s").read_text(encoding="utf-8")
            self.assertIn(".balign 16", asm)
            self.assertIn(f".globl {self.BIN_SYMBOL}", asm)
            self.assertIn(f".type {self.BIN_SYMBOL}, %object", asm)
            self.assertIn(f"{self.BIN_SYMBOL}:", asm)
            self.assertIn(".incbin \"", asm)
            self.assertIn(self.BIN_SYMBOL + ".bin", asm)
            self.assertIn(f".size {self.BIN_SYMBOL}, . - {self.BIN_SYMBOL}", asm)
            c_text = (out_dir / "sssvnx_asset_symbols.c").read_text(encoding="utf-8")
            self.assertIn(f"extern unsigned char {self.BIN_SYMBOL}[];", c_text)
            self.assertIn(
                f"(uintptr_t){self.BIN_SYMBOL}, 0x010084A0U", c_text)

    def test_gen_game_assets_rejects_non_whitelisted_bin(self):
        with tempfile.TemporaryDirectory() as td:
            root, rom_path, sssv_root, converter, pattern, rom = \
                self.make_workspace(td)
            # Positive control: the exact whitelisted entry must succeed.
            table_path = self.write_table(root, self.bin_entry(), rom)
            proc = self.invoke(table_path, rom_path, sssv_root, root / "out_ok")
            self.assertEqual(proc.returncode, 0,
                             f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}")

            bad_symbol = self.bin_entry()
            bad_symbol["image_symbol"] = "D_010084A0_41D70_other_bin"
            bad_path = self.bin_entry()
            bad_path["path"] = "data/D_010084A0_41D70"
            for label, entry in (("symbol", bad_symbol), ("path", bad_path)):
                with self.subTest(case=label):
                    table_path = self.write_table(root, entry, rom)
                    out_dir = root / ("out_" + label)
                    proc = self.invoke(table_path, rom_path, sssv_root, out_dir)
                    self.assertNotEqual(
                        proc.returncode, 0,
                        f"non-whitelisted bin asset must fail ({label})")


# ---------------------------------------------------------------------------
# D. Staging transform and CMake wiring
# ---------------------------------------------------------------------------


class DanHeaderTransformTest(unittest.TestCase):
    def setUp(self):
        self.stage = load_tool("stage_game_sources_dan", "stage_game_sources.py")

    @staticmethod
    def synthetic_dan_header():
        lines = ["#ifndef DAN_H", "#define DAN_H", ""]
        names = []
        for index in range(33):
            name = f"D_803F{0x8000 + index:04X}_7D{0x1000 + index:04X}"
            names.append(name)
            lines.append(f"extern RigAnimation {name}[];")
        entries = ", ".join(f"{{ {name}, NULL }}" for name in names)
        lines.extend([
            "",
            "ExtraRomData D_803B6890_7C7F40[33] = { { __7D1AD0SegmentRomStart } };",
            f"ClipData D_803B7000_7C86B0[33] = {{ {entries} }};",
            "#endif",
            "",
        ])
        return "\n".join(lines)

    def test_transform_dan_header_synthetic_and_failures(self):
        transform = require_attr(self, self.stage, "transform_dan_header",
                                 "stage_game_sources.py")
        text = self.synthetic_dan_header()
        pattern = re.compile(
            r"^extern RigAnimation (D_[0-9A-Fa-f]{8}_[0-9A-Fa-f]{6})\[\];$",
            re.M,
        )
        self.assertEqual(len(pattern.findall(text)), 33)
        expected = pattern.sub(r"extern RigAnimation \1;", text)
        marker = "ClipData D_803B7000_7C86B0[33] = {"
        head, tail = expected.split(marker, 1)
        block, rest = tail.split("};", 1)
        for name in pattern.findall(text):
            block = block.replace(name, "&" + name)
        expected = head + marker + block + "};" + rest
        result = transform(text)
        self.assertEqual(result, expected)
        self.assertEqual(result.count("extern RigAnimation D_"), 33)
        self.assertNotRegex(result, r"extern RigAnimation [^\n]*\[\];")
        self.assertIn("ExtraRomData D_803B6890_7C7F40[33] = { { __7D1AD0SegmentRomStart } };",
                      result)
        self.assertIn("{ &D_803F8000_7D1000, NULL }", result)

        lines = text.splitlines()
        extern_indices = [i for i, line in enumerate(lines)
                          if line.startswith("extern RigAnimation ")]
        missing_one = "\n".join(
            line for i, line in enumerate(lines) if i != extern_indices[0]) + "\n"
        with self.assertRaises(ValueError):
            transform(missing_one)
        extra_one = text.replace(
            "#endif",
            "extern RigAnimation D_803F9999_7D9999[];\n#endif", 1)
        with self.assertRaises(ValueError):
            transform(extra_one)
        drifted = text.replace(
            "extern RigAnimation D_803F8000_7D1000[];",
            "extern RigAnimation D_803F8000_7D1000[4];", 1)
        self.assertNotEqual(drifted, text)
        with self.assertRaises(ValueError):
            transform(drifted)

    def test_transform_dan_header_pinned_dan_h(self):
        transform = require_attr(self, self.stage, "transform_dan_header",
                                 "stage_game_sources.py")
        dan_h = PIN / "src.us" / "sssv" / "dan.h"
        if not dan_h.is_file():
            self.skipTest("pinned dan.h not present")
        text = dan_h.read_text(encoding="utf-8", errors="replace")
        pattern = re.compile(
            r"^extern RigAnimation (D_[0-9A-Fa-f]{8}_[0-9A-Fa-f]{6})\[\];$",
            re.M,
        )
        self.assertEqual(len(pattern.findall(text)), 33)
        expected = pattern.sub(r"extern RigAnimation \1;", text)
        marker = "ClipData D_803B7000_7C86B0[33] = {"
        head, tail = expected.split(marker, 1)
        block, rest = tail.split("};", 1)
        for name in pattern.findall(text):
            block = block.replace(name, "&" + name)
        expected = head + marker + block + "};" + rest
        result = transform(text)
        self.assertEqual(result, expected)
        self.assertEqual(len(re.findall(r"^extern RigAnimation D_\w+;$", result, re.M)),
                         33)
        self.assertNotRegex(result, r"extern RigAnimation [^\n]*\[\];")
        self.assertIn("ExtraRomData D_803B6890_7C7F40[33] = {", result)
        self.assertIn("ClipData D_803B7000_7C86B0[33] = {", result)
        self.assertIn("{ &D_803FF2E8_7D2EF8, D_803B6B2C_7C81DC, }", result)


class Overlay2WiringTest(unittest.TestCase):
    def test_cmake_overlay2_references_generators_sources_and_dependencies(self):
        text = CMAKE.read_text(encoding="utf-8", errors="replace")
        required = (
            "gen_dan_data.py",
            "7C6F90",
            "asm/data/7C6F90.data.s",
            "src/sssvnx_standalone_data_7C6F90.c",
            "sssvnx_dan_data.c",
            "sssvnx_dan_ram.s",
            "src.us/sssv/dan.h",
            "src.us/sssv/dan.c",
            "src.us/data/7D1AD0.c",
            "src.us/data/7D2F50.c",
            "gen_overlay2_data.py",
            "sssvnx_gorilla_data.c",
            "sssvnx_pose_707310.c",
            "sssvnx_particle_data.c",
            "asm/data/overlay2_6DCA10.data.s",
            "asm/data/sssv/animals/gorilla.data.s",
            "src.us/overlay2_7312E0.c",
            "src.us/overlay2_6DCA10.c",
            "src.us/sssv/animals/rabbit.c",
            "src.us/sssv/animals/scorpion.c",
        )
        for token in required:
            with self.subTest(token=token):
                self.assertTrue(token in text,
                                f"CMakeLists.txt missing {token!r}")

    def test_stage_game_sources_wires_dan_header_and_overlay2_data(self):
        source = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8", errors="replace")
        self.assertTrue("transform_dan_header" in source,
                        "stage_game_sources.py missing transform_dan_header")
        self.assertGreaterEqual(source.count("transform_dan_header"), 2,
                                "transform_dan_header must be defined and called")
        for token in ("dan.h", "dan.c", "7C6F90"):
            with self.subTest(token=token):
                self.assertTrue(token in source,
                                f"stage_game_sources.py missing {token!r}")


if __name__ == "__main__":
    unittest.main()
