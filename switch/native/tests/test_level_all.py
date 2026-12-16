"""Offline all-level validator for the serialized N64 level boundary.

Uses the verified local US 1.0 ROM and pinned mkst/sssv tables at test time.
ROM bytes stay in memory only; no ROM-derived bytes are committed.
"""

from __future__ import annotations

import contextlib
import hashlib
import importlib.util
import io
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from collections import Counter
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
ROM_PATH = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
ROM_SHA256 = "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473"
LEVEL_ORDER = [12, 11, 9, 4, 0, 1, 2, 5, 7, 6, 10, 13, 14, 15, 3]
TEXTURE_BUFFER_BYTES = 0x224C0
SLOT_AB8 = 0xAB8
SLOT_800 = 0x800
OBJECTS_CAPACITY = 0x9C40


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    with contextlib.redirect_stdout(io.StringIO()):
        spec.loader.exec_module(module)
    return module


def load_reference_sets():
    module = load_module("level_loader_host_test_oracle",
                         TESTS / "build_level_loader_host_test.py")
    supported = (set(module.COND_TYPES) | set(module.REGULAR_TYPES) |
                 set(module.SIMPLE_TYPES) | set(module.NO_FIELD_TYPES) |
                 set(module.CUSTOM_COMMAND_SWAPS))
    return supported


class LevelAllContracts(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (PIN / "src.us" / "overlay2_72C680.c").is_file() or not ROM_PATH.is_file():
            raise unittest.SkipTest("pinned checkout or verified ROM not present")
        cls.rom = ROM_PATH.read_bytes()
        if hashlib.sha256(cls.rom).hexdigest().upper() != ROM_SHA256:
            raise unittest.SkipTest("verified ROM SHA-256 mismatch")
        cls.source = (PIN / "src.us" / "overlay2_72C680.c").read_text(encoding="utf-8")
        with tempfile.TemporaryDirectory(prefix="sssv_level_all_") as tmp:
            out = Path(tmp)
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "gen_rom_segments.py"),
                 "--sssv", str(PIN), "--rom", str(ROM_PATH),
                 "--out-dir", str(out), "--overlay2-linked"],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, encoding="utf-8", errors="replace")
            if proc.returncode != 0:
                raise AssertionError("gen_rom_segments failed:\n" + proc.stdout)
            values = {}
            for line in (out / "sssvnx_rom_segments.s").read_text().splitlines():
                m = re.match(r"\s*\.set\s+([A-Za-z0-9_]+),\s*(0x[0-9A-Fa-f]+)", line)
                if m:
                    values[m.group(1)] = int(m.group(2), 16)
        cls.values = values
        cls.rncu = load_module("rncu_level_all", PIN / "tools" / "rncu.py")
        cls.supported_commands = load_reference_sets()

    @classmethod
    def pairs(cls, table: str):
        m = re.search(r"static u8 \*" + table + r"\[[^\]]*\]\s*=\s*\{(.*?)\};",
                      cls.source, re.S)
        assert m is not None, table
        body = re.sub(r"//[^\n]*", "", m.group(1))
        body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
        items = re.findall(r"_([A-Za-z0-9_]+?)SegmentRom(?:Start|End)", body)
        assert len(items) % 2 == 0, table
        return [(items[i], items[i + 1]) for i in range(0, len(items), 2)]

    def segment(self, name: str, endname: str) -> bytes:
        sa = self.values["_" + name + "SegmentRomStart"]
        sb = self.values["_" + endname + "SegmentRomEnd"]
        return self.rom[sa:sb]

    def rnc_unpack(self, chunk: bytes) -> bytes:
        self.assertEqual(chunk[:3], b"RNC")
        self.assertEqual(chunk[3], 1, "method 1")
        csize = int.from_bytes(chunk[8:12], "big")
        usize = int.from_bytes(chunk[4:8], "big")
        self.assertLessEqual(18 + csize, len(chunk))
        with contextlib.redirect_stdout(io.StringIO()):
            out = bytes(self.rncu.RncUnpackerMethod1(chunk[:18 + csize]).unpack())
        self.assertEqual(len(out), usize)
        return out

    def test_level_table_shape_and_contracts(self):
        levels = self.pairs("levelData")
        self.assertEqual(len(levels), 36)
        all_types = Counter()
        problems = []
        max_obj_span = 0
        max_geo_faces = 0
        for name, _ in self.pairs("levelObjects"):
            span = len(self.segment(name, _))
            max_obj_span = max(max_obj_span, span)
        self.assertEqual(max_obj_span, 0x9990)
        self.assertLessEqual(max_obj_span, OBJECTS_CAPACITY)
        for name, endname in levels:
            blob = self.segment(name, endname)
            self.assertLessEqual(len(blob), 0x40000)
            stream = self.rnc_unpack(blob)
            self.assertLessEqual(len(stream), 0x25800)
            p = 0
            order = []
            sections = {}
            while p < len(stream):
                tag = stream[p]
                p += 1
                if tag == 3:
                    order.append(3)
                    break
                if stream[p:p + 3] == b"RNC":
                    csize = int.from_bytes(stream[p + 8:p + 12], "big")
                    payload = self.rnc_unpack(stream[p:p + 18 + csize])
                    p += 18 + csize
                else:
                    n = int.from_bytes(stream[p:p + 4], "big")
                    payload = stream[p + 4:p + 4 + n]
                    problems.append((name, "raw chunk", tag))
                    p += 4 + n
                self.assertLessEqual(len(payload), 0x40000)
                sections[tag] = payload
                order.append(tag)
            if order != LEVEL_ORDER:
                problems.append((name, "order", order))
            if len(stream) - p > 1:
                problems.append((name, "unexpected trailing bytes", len(stream) - p))

            dat = sections[12]
            if len(dat) != 0xA0:
                problems.append((name, ".dat len", len(dat)))
            segment_id = struct.unpack(">h", dat[0x20:0x22])[0]
            texture_bank = struct.unpack(">h", dat[0x52:0x54])[0]
            if not (0 <= segment_id <= 5):
                problems.append((name, "segment", segment_id))
            lut_bank = 0 if segment_id in (4, 5) else segment_id
            max_level = 11 if lut_bank == 0 else 10
            if not (1 <= texture_bank <= max_level):
                problems.append((name, "textureBank", segment_id, texture_bank))

            def counted(section, record_size, max_count, label):
                n = struct.unpack(">H", section[:2])[0]
                if n > max_count or 2 + n * record_size != len(section):
                    problems.append((name, label, n, len(section)))
                return n

            counted(sections[0], 22, 0x7FFF, "cob")
            counted(sections[1], 16, 0x7FFF, "can")
            counted(sections[2], 6, 0x7FFF, "joi")
            counted(sections[5], 8, 64, "rng")
            counted(sections[7], 26, 0x7FFF, "cha")
            counted(sections[13], 28, 128, "cam")
            counted(sections[15], 8, 64, "type15")

            # Semantic guards matching the staged loader (all verified US
            # level data must pass them).
            cmd_count = (struct.unpack(">H", sections[4][:2])[0] - 2) // 10
            cob = sections[0]
            for i in range(struct.unpack(">H", cob[:2])[0]):
                rec = cob[2 + i * 22:24 + i * 22]
                (oid, _x, _z, _y, _zr, _ang, _unkc, _scale, ref, unk12,
                 cmd_len, _unk15) = struct.unpack(">HhhhhhHHHHBB", rec)
                if oid >= 247:
                    problems.append((name, "cob id", oid))
                if ref != 0 and ((ref - 1) >= cmd_count or
                                 (ref - 1) + cmd_len >= cmd_count):
                    problems.append((name, "cob command ref", ref, cmd_len, cmd_count))
                if unk12 > cmd_count:
                    problems.append((name, "cob cmdIndex", unk12, cmd_count))
            can = sections[1]
            can_count = struct.unpack(">H", can[:2])[0]
            for i in range(can_count):
                rec = can[2 + i * 16:18 + i * 16]
                (cid, _x, _z, _y, _rot, _hp, unkC, unkE) = struct.unpack(
                    ">HhhhhhHH", rec)
                if cid >= 68:
                    problems.append((name, "can id", cid))
                if unkC > cmd_count or unkE > cmd_count:
                    problems.append((name, "can cmdIndex/ref", unkC, unkE, cmd_count))
            if can_count > 50:
                problems.append((name, "can capacity", can_count))
            joi = sections[2]
            for i in range(struct.unpack(">H", joi[:2])[0]):
                rec = joi[2 + i * 6:8 + i * 6]
                par, child, ref = struct.unpack(">HHH", rec)
                for v in (par, child):
                    if v >= 1000:
                        if v - 1000 >= can_count:
                            problems.append((name, "joi animal ref", v, can_count))
                    elif v > 169:
                        problems.append((name, "joi object ref", v))
                if ref >= 8:
                    problems.append((name, "joi referenceIdx", ref))
            cha = sections[7]
            for i in range(struct.unpack(">H", cha[:2])[0]):
                rec = cha[2 + i * 26:28 + i * 26]
                for off in (14, 22):
                    v = struct.unpack(">h", rec[off:off + 2])[0]
                    if v != -1 and not (0 <= v <= 169):
                        problems.append((name, "cha object ref", v))
            if len(sections[11]) != 3072:
                problems.append((name, "mat", len(sections[11])))
            if len(sections[9]) != 65 * 97 * 8:
                problems.append((name, "map", len(sections[9])))
            if len(sections[14]) != 2048:
                problems.append((name, "type14", len(sections[14])))

            cmd = sections[4]
            byte_count = struct.unpack(">H", cmd[:2])[0]
            if byte_count != len(cmd) or byte_count < 2 or (byte_count - 2) % 10:
                problems.append((name, ".cmd framing", byte_count, len(cmd)))
            count = (byte_count - 2) // 10 if byte_count >= 2 else 0
            if count > 1666:
                problems.append((name, ".cmd count", count))
            for i in range(count):
                rec = cmd[2 + i * 10:12 + i * 10]
                cmd_type = struct.unpack(">H", rec[:2])[0]
                all_types[cmd_type] += 1
                if cmd_type not in self.supported_commands:
                    problems.append((name, "command type", cmd_type))
                if cmd_type in (16, 17) and rec[2] >= 247:
                    problems.append((name, "command object id", cmd_type, rec[2]))
                if cmd_type in (0x5F, 0x60) and rec[2] >= 68:
                    problems.append((name, "command animal id", cmd_type, rec[2]))
                if cmd_type in (14, 72):
                    cmd_idx = struct.unpack(">H", rec[2:4])[0]
                    if cmd_idx >= count:
                        problems.append((name, "command index", cmd_type, cmd_idx, count))

            paf = sections[6]
            paf_count = struct.unpack(">H", paf[:2])[0]
            if paf_count > 64:
                problems.append((name, "paf count", paf_count))
            q = 2
            used = 0
            for _ in range(paf_count):
                if q >= len(paf):
                    problems.append((name, "paf truncated"))
                    break
                length = paf[q]
                q += 1
                used += 1 + length * 3
                if q + length * 3 > len(paf):
                    problems.append((name, "paf record"))
                    break
                q += length * 3
            if used > 1100:
                problems.append((name, "paf capacity", used))
            expected_len = 2 + used
            padded = expected_len + (expected_len & 1)
            if len(paf) != padded:
                problems.append((name, "paf padded length", len(paf), padded))
            if padded != expected_len and paf[expected_len] != 0:
                problems.append((name, "paf pad byte", paf[expected_len]))

            geo = sections[10]
            off = 0
            cells = 0
            faces = 0
            while cells < 24:
                if off + 52 > len(geo):
                    problems.append((name, "geo truncated"))
                    break
                flags = struct.unpack(">H", geo[off:off + 2])[0]
                off += 52
                faces += 1
                if flags & 2:
                    cells += 1
            max_geo_faces = max(max_geo_faces, faces)
            if cells != 24:
                problems.append((name, "geo cells", cells))
            if len(geo) - off != 4 or any(geo[off:]):
                problems.append((name, "geo tail", len(geo) - off, geo[off:].hex()))
        self.assertEqual(problems, [])
        self.assertEqual(len(all_types), 92)
        self.assertEqual(max_geo_faces, 2083)

    def test_all_referenced_texture_and_object_spans_fit(self):
        tables = {
            "biomeRgba16MipmapTextures": None,
            "biomeIa16MipmapTextures": None,
            "biomeRgba16Textures": None,
            "levelRgba16MipmapTextures": None,
            "levelRgba16Textures": None,
            "levelObjects": None,
        }
        for table in tables:
            pairs = self.pairs(table)
            for name, endname in pairs:
                blob = self.segment(name, endname)
                self.assertGreater(len(blob), 0, "%s %s empty" % (table, name))
                self.assertLessEqual(len(blob), 0x40000)
                if table != "levelObjects":
                    self.assertEqual(blob[:3], b"RNC", "%s %s" % (table, name))
                    self.assertEqual(blob[3], 1)
                    csize = int.from_bytes(blob[8:12], "big")
                    usize = int.from_bytes(blob[4:8], "big")
                    self.assertLessEqual(18 + csize, len(blob))
                    if usize:
                        self.assertLessEqual(usize, TEXTURE_BUFFER_BYTES)
                        if table == "biomeRgba16MipmapTextures" and "jungle" in name:
                            self.assertGreater(usize, 20 * SLOT_AB8)
                            self.assertLessEqual(usize, 21 * SLOT_AB8)
                        if table == "biomeRgba16MipmapTextures" and "jungle" not in name:
                            self.assertLessEqual(usize, 20 * SLOT_AB8)
                        if table == "biomeIa16MipmapTextures":
                            self.assertLessEqual(usize, 8 * SLOT_AB8)
                        if table == "biomeRgba16Textures":
                            self.assertLessEqual(usize, 10 * SLOT_800)
                        if table == "levelRgba16MipmapTextures":
                            self.assertLessEqual(usize, 12 * SLOT_AB8)
                        if table == "levelRgba16Textures":
                            self.assertLessEqual(usize, 5 * SLOT_800)

    def test_intro_cmdtype61_contract(self):
        """Actual INTRO tag-4 command table uses the CmdType61 nibble layout.

        The raw record bytes stay big-endian wire data. The pinned executor
        (overlay2_725D10.c case 0x3D) and svle both interpret the high nibble
        as the first operation and the low nibble as the optional second.
        """
        names = self.pairs("levelData")
        self.assertEqual(len(names), 36)
        self.assertEqual(names[35], ("levels_INTRO", "levels_INTRO"))
        stream = self.rnc_unpack(self.segment(*names[35]))
        pos = 0
        order = []
        commands = None
        while pos < len(stream):
            tag = stream[pos]
            pos += 1
            order.append(tag)
            if tag == 3:
                break
            self.assertEqual(stream[pos:pos + 3], b"RNC")
            self.assertLessEqual(pos + 18, len(stream))
            end = pos + 18 + int.from_bytes(stream[pos + 8:pos + 12], "big")
            self.assertLessEqual(end, len(stream))
            if tag == 4:
                commands = self.rnc_unpack(stream[pos:end])
            pos = end
        self.assertEqual(order, LEVEL_ORDER)
        self.assertIsNotNone(commands)
        self.assertEqual(int.from_bytes(commands[:2], "big"), len(commands))
        self.assertEqual((len(commands) - 2) % 10, 0)
        records = list(struct.iter_unpack(">HhhhBB", commands[2:]))
        self.assertEqual(len(records), 425)
        cmd61 = [(i, rec) for i, rec in enumerate(records) if rec[0] == 61]
        self.assertEqual(len(cmd61), 58)
        unequal = sum((rec[5] >> 4) != (rec[5] & 15) for _, rec in cmd61)
        self.assertEqual(unequal, 34)
        progress = [(i, rec) for i, rec in cmd61 if rec[4] == 36]
        self.assertEqual([i for i, _ in progress], [0, 391])
        self.assertEqual(progress[0][1][1:], (8, 16, 0, 36, 0x60))
        self.assertEqual(progress[1][1][1:],
                         (0x7FA3, 0x0080, 0, 36, 0x60))
        states = (PIN / "include" / "states.h").read_text(encoding="utf-8")
        self.assertIn("#define CMD_LOGICAL_OR        6", states)
        high = 0x60 >> 4
        low = 0x60 & 15
        self.assertEqual((high, low), (6, 0))
        self.assertEqual(8 | 16, 24)
        self.assertEqual(24 | 0x80, 152)
        self.assertEqual(8 | 0x80, 136)
        # The synthetic progress sample in the host regression matches the
        # IDX 391 expression shape: current progress OR 0x80.
        self.assertEqual((0x7FA3, 0x0080), (36 + 0x7F7F, 0x80))

    def test_c_contract_constants(self):
        header = (REPO / "switch" / "native" / "compat" / "sssvnx_level.h").read_text()
        header = header.replace("\\\n", " ")
        constants = {}
        for m in re.finditer(r"#define\s+(SSSVNX_LEVEL_[A-Z0-9_]+)\s+([^\n/]+)", header):
            expr = re.sub(r"(?<=\d)[uU]\b", "", m.group(2).strip())
            constants[m.group(1)] = int(eval(expr, {"__builtins__": {}}, dict(constants)))
        self.assertEqual(constants["SSSVNX_LEVEL_SCRATCH_CAPACITY"], 0x25800)
        self.assertEqual(constants["SSSVNX_LEVEL_D80100000_CAPACITY"], 0x40000)
        self.assertEqual(constants["SSSVNX_LEVEL_COMMAND_CAPACITY"], 1666)
        self.assertEqual(constants["SSSVNX_LEVEL_COMMAND_RECORD_BYTES"], 10)
        self.assertEqual(constants["SSSVNX_LEVEL_OBJECTS_CAPACITY"], 0x9C40)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_BUFFER_BYTES"], 0x224C0)
        self.assertEqual(constants["SSSVNX_LEVEL_BA16_SLOT"], 0xAB8)
        self.assertEqual(constants["SSSVNX_LEVEL_BA8_SLOT"], 0x800)
        self.assertEqual(constants["SSSVNX_LEVEL_WAYPOINT_COUNT_CAPACITY"], 64)
        self.assertEqual(constants["SSSVNX_LEVEL_WAYPOINT_BYTES_CAPACITY"], 1100)
        self.assertEqual(constants["SSSVNX_LEVEL_REGION_CAPACITY"], 65)
        self.assertEqual(constants["SSSVNX_LEVEL_CAMERA_CAPACITY"], 128)
        self.assertEqual(constants["SSSVNX_LEVEL_TYPE14_BYTES"], 2048)
        self.assertEqual(constants["SSSVNX_LEVEL_TYPE15_ENTRIES"], 64)
        self.assertEqual(constants["SSSVNX_LEVEL_OBJECT_DATA_COUNT"], 247)
        self.assertEqual(constants["SSSVNX_LEVEL_ANIMAL_DEF_COUNT"], 68)
        self.assertEqual(constants["SSSVNX_LEVEL_OBJECT_ENTITY_COUNT"], 170)
        self.assertEqual(constants["SSSVNX_LEVEL_ANIMAL_SLOT_CAPACITY"], 50)
        self.assertEqual(constants["SSSVNX_LEVEL_JOI_REFERENCE_CAPACITY"], 8)
        self.assertEqual(constants["SSSVNX_LEVEL_GEO_MAX_FACES"], 2083)
        slot16 = constants["SSSVNX_LEVEL_BA16_SLOT"]
        slot8 = constants["SSSVNX_LEVEL_BA8_SLOT"]
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_OFFSET"], 0)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_OFFSET"], 20 * slot16)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_BIOME_IA16_OFFSET"], 32 * slot16)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_OFFSET"], 40 * slot16)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_OFFSET"],
                         40 * slot16 + 5 * slot8)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_BYTES"], 21 * slot16)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_BYTES"], 12 * slot16)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_BIOME_IA16_BYTES"], 8 * slot16)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_BYTES"], 5 * slot8)
        self.assertEqual(constants["SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_BYTES"], 10 * slot8)


if __name__ == "__main__":
    unittest.main()
