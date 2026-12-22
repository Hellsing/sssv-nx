"""Tests for runtime asset skeleton generation and payload audit tooling."""
from __future__ import annotations

import json
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
ROM = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
STAGES = [
    REPO / "out" / "native" / "staged" / "sssv-s67-final",
    REPO / "out" / "native" / "staged" / "s63-pin",
    REPO / "out" / "native" / "staged" / "sssv-s56",
    REPO / "out" / "native" / "staged" / "sssv-s56-audio",
]
STAGE = next((p for p in STAGES
              if (p / "assets" / "sssvnx_asset_table.json").is_file()), STAGES[0])
BUILDS = [
    REPO / "out" / "native" / "build-s67-final",
    REPO / "out" / "native" / "build-s63-pin",
    REPO / "out" / "native" / "build-m04a-s56-base",
    REPO / "out" / "native" / "build-m04a-s56-audio",
]
BUILD = next((p for p in BUILDS if (p / "sssv-nx.nro").is_file()), BUILDS[0])
OLD_BUILD = REPO / "out" / "native" / "build-m04a-s55-audio"
sys.path.insert(0, str(TOOLS))
import audit_runtime_payload as audit  # noqa: E402
import gen_runtime_assets as runtime_assets  # noqa: E402


def minimal_elf_with_sections(sections):
    """sections: list of (name, sh_type, flags, data). Returns ELF64 bytes."""
    names = bytearray(b"\0")
    name_offsets = []
    for name, *_rest in sections:
        name_offsets.append(len(names))
        names.extend(name.encode() + b"\0")
    shstr_name_off = len(names)
    names.extend(b".shstrtab\0")
    body = bytearray(64)
    offsets = []
    for _name, _typ, _flags, data in sections:
        offsets.append(len(body))
        body.extend(data)
    shstr_off = len(body)
    body.extend(names)
    while len(body) % 8:
        body.append(0)
    shoff = len(body)
    shnum = len(sections) + 2
    shstrndx = len(sections) + 1
    sh = bytearray()
    for i, (name, typ, flags, data) in enumerate(sections):
        sh += struct.pack("<IIQQQQIIQQ", name_offsets[i], typ, flags, 0,
                          offsets[i], len(data), 0, 0, 1, 0)
    sh += struct.pack("<IIQQQQIIQQ", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    sh += struct.pack("<IIQQQQIIQQ", shstr_name_off, 3, 0, 0, shstr_off,
                      len(names), 0, 0, 1, 0)
    body.extend(sh)
    ident = b"\x7fELF" + bytes([2, 1, 1, 0]) + b"\0" * 8
    struct.pack_into("<16sHHIQQQIHHHHHH", body, 0, ident, 3, 183, 1, 0, 64,
                     shoff, 0, 64, 56, 0, 64, shnum, shstrndx)
    return bytes(body)


class SkeletonSourceAuditTest(unittest.TestCase):
    def test_valid_bss_skeleton_and_pointer_table_pass(self):
        text = (
            "Gfx D_0100[2];\n"
            "Vtx D_0200[3];\n"
            "s16 *D_0300[2] = {\n    D_0200,\n    D_0201,\n};\n"
            "__asm__(\".set alias, D_0200 + 0x4\\n\");\n"
        )
        self.assertEqual(audit.check_skeleton_text("ok.c", text), [])

    def test_numeric_data_initializer_is_rejected(self):
        text = "Vtx blob[1] = { { { 1, 2, 3 }, 0, { 4, 5 }, { 6, 7, 8, 255 } } };\n"
        errs = audit.check_skeleton_text("bad.c", text)
        self.assertTrue(errs and "data initializer" in errs[0])

    def test_scalar_and_string_initializers_are_rejected(self):
        self.assertTrue(audit.check_skeleton_text(
            "bad.c", "static const char x[] = \"payload\";\n"))
        self.assertTrue(audit.check_skeleton_text(
            "bad.c", "int x = 0x1234;\n"))

    def test_incbin_and_asm_directives_are_rejected(self):
        self.assertTrue(audit.check_skeleton_text(
            "bad.s", '    .incbin "blob.bin"\n'))
        self.assertTrue(audit.check_skeleton_text(
            "bad.s", "    .byte 0x01, 0x02\n"))
        self.assertTrue(audit.check_skeleton_text(
            "bad.c", '__asm__(".byte 0x01, 0x02\\n");\n'))
        self.assertTrue(audit.check_skeleton_text(
            "bad.c", '__asm__(".incbin \\"blob.bin\\"\\n");\n'))

    def test_plain_asm_allows_bss_only_and_rejects_data(self):
        good = (
            "    .section .bss.bank,\"aw\",%nobits\n"
            "    .balign 16\n"
            "    .globl bank\n"
            "    .type bank, %object\n"
            "    .size bank, 0x10\n"
            "bank:\n"
            "    .zero 0x10\n"
            "    .set alias, bank + 0x4\n"
        )
        self.assertEqual(audit.check_skeleton_text("ok.s", good), [])
        self.assertTrue(audit.check_skeleton_text(
            "bad.s", "    .word 0x12345678\n"))
        self.assertTrue(audit.check_skeleton_text(
            "bad.s", "    .zero payload\n"))

    def test_pointer_table_rejects_numeric_tokens(self):
        text = "s16 *D_0300[2] = { 0x1234, D_0200 };\n"
        self.assertTrue(audit.check_skeleton_text("bad_ptr.c", text))


class MapAndObjectAuditTest(unittest.TestCase):
    def test_map_requires_runtime_assets_and_rejects_payload_objects(self):
        good = (
            "native/libsssvnx_game.a(sssvnx_runtime_data.c.obj)\n"
            "native/CMakeFiles/sssvnx_libultra_compat.dir/src/sssvnx_archive.c.obj\n"
            "native/CMakeFiles/sssvnx-native.dir/assets/sssvnx_asset_table.c.obj\n"
        )
        self.assertEqual(audit.check_map_text(good), [])
        bad_data = good + "\n out/native/staged/sssv/src.us/data/foo.c.obj\n"
        self.assertTrue(any("src.us/data" in e for e in audit.check_map_text(bad_data)))
        bad_incbin = good + "\n assets/sssvnx_game_assets.s.obj\n"
        self.assertTrue(any("incbin" in e for e in audit.check_map_text(bad_incbin)))
        missing = "native/other.obj\n"
        self.assertGreaterEqual(len(audit.check_map_text(missing)), 3)

    def test_elf_section_inspection_and_generated_object_rules(self):
        clean = minimal_elf_with_sections([
            (".bss.big", 8, 0x3, b""),
            (".text", 1, 0x6, b"\x00" * 16),
        ])
        self.assertEqual(audit.elf_alloc_data_sections(clean), [])
        with self.assertRaises(ValueError):
            audit.elf_sections(b"not an elf")
        dirty = minimal_elf_with_sections([
            (".rodata.payload", 1, 0x2, b"\xAA" * 64),
            (".data.rel.local.ptr", 1, 0x3, b"\x00" * 16),
        ])
        secs = audit.elf_alloc_data_sections(dirty)
        self.assertIn((".rodata.payload", "PROGBITS", 64), secs)
        with tempfile.TemporaryDirectory() as td:
            p = pathlib.Path(td) / "sssvnx_game_assets.c.obj"
            p.write_bytes(dirty)
            self.assertTrue(audit.check_generated_object(p))
            bad = pathlib.Path(td) / "sssvnx_glyph_widths.c.obj"
            bad.write_bytes(b"\x7fELF" + b"\0" * 20)
            self.assertTrue(audit.check_generated_object(bad))
            p2 = pathlib.Path(td) / "sssvnx_runtime_data.c.obj"
            p2.write_bytes(dirty)
            self.assertTrue(audit.check_generated_object(p2))
            allowed = minimal_elf_with_sections([
                (".data.rel.local.D_pointer_table", 1, 0x3, b"\x00" * 128),
                (".bss.storage", 8, 0x3, b""),
            ])
            p3 = pathlib.Path(td) / "sssvnx_runtime_data.c.obj"
            p3.write_bytes(allowed)
            self.assertEqual(audit.check_generated_object(p3), [])
            nonzero = minimal_elf_with_sections([
                (".data.rel.local.D_pointer_table", 1, 0x3,
                 b"\x01" + b"\x00" * 127),
            ])
            p4 = pathlib.Path(td) / "sssvnx_runtime_data.c.obj"
            p4.write_bytes(nonzero)
            self.assertTrue(audit.check_generated_object(p4))
            table_bad = minimal_elf_with_sections([
                (".data.payload", 1, 0x3, b"\xAA" * 16),
            ])
            p5 = pathlib.Path(td) / "sssvnx_asset_table.c.obj"
            p5.write_bytes(table_bad)
            self.assertTrue(audit.check_generated_object(p5))
            table_ok = minimal_elf_with_sections([
                (".rodata.meta", 1, 0x2, b"descriptor names"),
            ])
            p6 = pathlib.Path(td) / "sssvnx_asset_table.c.obj"
            p6.write_bytes(table_ok)
            self.assertEqual(audit.check_generated_object(p6), [])


def _make_audit_fixture(td: pathlib.Path):
    stage = td / "stage"
    src = stage / "src"
    assets = stage / "assets"
    src.mkdir(parents=True)
    assets.mkdir(parents=True)
    for path in audit.skeleton_paths(stage):
        path.parent.mkdir(parents=True, exist_ok=True)
        if path.suffix == ".s":
            path.write_text("    .zero 8\n", encoding="utf-8")
        else:
            path.write_text("unsigned char placeholder;\n", encoding="utf-8")
    obj_dir = td / "objs"
    obj_dir.mkdir()
    objects = []
    for name in sorted(audit.REQUIRED_OBJECT_NAMES):
        if name == "sssvnx_runtime_data.c.obj":
            blob = minimal_elf_with_sections([
                (".data.rel.local.ptr", 1, 0x3, b"\x00" * 128),
            ])
        elif name == "sssvnx_asset_table.c.obj":
            blob = minimal_elf_with_sections([
                (".rodata.meta", 1, 0x2, b"metadata-only"),
            ])
        else:
            blob = minimal_elf_with_sections([(".bss.x", 8, 0x3, b"")])
        path = obj_dir / name
        path.write_bytes(blob)
        objects.append(path)
    rom = td / "rom.bin"
    rom_bytes = bytes(((i * 37 + 11) & 0xFF) for i in range(128))
    rom.write_bytes(rom_bytes)
    meta = {
        "descriptors": [
            {"name": "synthetic_blob", "kind": 1, "rom_offset": 0,
             "size": 64, "capacity": 64, "aux": 0, "flags": 0},
        ],
        "typed_recipes": [], "object_recipes": [], "rig_recipes": [],
    }
    metadata = td / "table.json"
    metadata.write_text(json.dumps(meta), encoding="utf-8")
    map_path = td / "build.map"
    map_path.write_text(
        "native/libsssvnx_game.a(sssvnx_runtime_data.c.obj)\n"
        "native/CMakeFiles/sssvnx_libultra_compat.dir/src/sssvnx_archive.c.obj\n"
        "native/CMakeFiles/sssvnx-native.dir/assets/sssvnx_asset_table.c.obj\n",
        encoding="utf-8")
    nro = td / "clean.nro"
    elf = td / "clean.elf"
    nro.write_bytes(b"clean nro" * 32)
    elf.write_bytes(b"clean elf" * 32)
    pos = td / "positive.bin"
    pos.write_bytes(b"prefix" + rom_bytes[:32] + b"suffix")
    return {
        "stage": stage, "elf": elf, "nro": nro, "map": map_path,
        "metadata": metadata, "rom": rom, "objects": objects,
        "object_root": None, "positive": pos, "rom_bytes": rom_bytes,
    }


class AuditInputValidationTest(unittest.TestCase):
    def test_missing_inputs_and_paths_fail_closed(self):
        result = audit.audit(None, None, None, None, None, None)
        self.assertTrue(result["errors"])
        with tempfile.TemporaryDirectory() as td:
            root = pathlib.Path(td)
            result = audit.audit(root / "missing-stage", root / "missing.elf",
                                 root / "missing.nro", root / "missing.map",
                                 root / "missing.json", root / "missing.rom")
            text = "\n".join(result["errors"])
            self.assertIn("missing generated object", text)
            self.assertIn("missing stage", text)
            self.assertIn("missing elf", text)

    def test_synthetic_audit_passes_and_detects_injected_payload(self):
        with tempfile.TemporaryDirectory() as td:
            fx = _make_audit_fixture(pathlib.Path(td))
            kwargs = dict(
                stage=fx["stage"], elf=fx["elf"], nro=fx["nro"],
                map_path=fx["map"], metadata=fx["metadata"],
                rom_path=fx["rom"], positive_elf=fx["positive"],
                object_files=fx["objects"],
            )
            clean = audit.audit(**kwargs)
            self.assertEqual(clean["errors"], [])
            self.assertGreater(clean["anchors"], 0)
            self.assertGreater(clean["positive_control_hits"], 0)
            fx["nro"].write_bytes(b"prefix" + fx["rom_bytes"][:32] + b"suffix")
            dirty_nro = audit.audit(**kwargs)
            self.assertTrue(any("NRO embeds" in e for e in dirty_nro["errors"]))
            fx["nro"].write_bytes(b"clean nro" * 32)
            fx["elf"].write_bytes(b"prefix" + fx["rom_bytes"][:32] + b"suffix")
            dirty_elf = audit.audit(**kwargs)
            self.assertTrue(any("ELF embeds" in e for e in dirty_elf["errors"]))
            fx["elf"].write_bytes(b"clean elf" * 32)
            fx["objects"][0].write_bytes(minimal_elf_with_sections([
                (".rodata.meta", 1, 0x2,
                 b"prefix" + fx["rom_bytes"][:32] + b"suffix"),
            ]))
            dirty_obj = audit.audit(**kwargs)
            self.assertTrue(any("object" in e for e in dirty_obj["errors"]))
            no_pos = audit.audit(**{k: v for k, v in kwargs.items()
                                    if k != "positive_elf"},
                                 require_positive_control=True)
            self.assertTrue(any("positive-control" in e for e in no_pos["errors"]))
            missing_pos = audit.audit(**{**kwargs,
                                         "positive_elf": pathlib.Path(td) / "nope"})
            self.assertTrue(any("missing positive-control" in e
                                for e in missing_pos["errors"]))

    def test_object_root_scan_requires_all_objects(self):
        with tempfile.TemporaryDirectory() as td:
            fx = _make_audit_fixture(pathlib.Path(td))
            root = pathlib.Path(td) / "objroot"
            root.mkdir()
            missing = audit.audit(
                fx["stage"], fx["elf"], fx["nro"], fx["map"], fx["metadata"],
                fx["rom"], object_root=root)
            text = "\n".join(missing["errors"])
            self.assertIn("missing generated object", text)
            for obj in fx["objects"]:
                (root / obj.name).write_bytes(obj.read_bytes())
            clean = audit.audit(
                fx["stage"], fx["elf"], fx["nro"], fx["map"], fx["metadata"],
                fx["rom"], object_root=root)
            self.assertEqual(clean["errors"], [])
            self.assertEqual(clean["checked_objects"],
                             len(audit.REQUIRED_OBJECT_NAMES))


class ImageBankPlanTest(unittest.TestCase):
    def _entry(self, symbol, vma, capacity=0x100, rom_start=0, bytes_=None):
        return {
            "symbol": symbol, "vma": vma, "capacity": capacity,
            "rom_start": rom_start,
            "bytes": capacity if bytes_ is None else bytes_,
        }

    def test_contiguous_slots_preserve_original_offsets(self):
        entries = [
            self._entry("base", 0x1000, 0x800, 0x100, 0x800),
            self._entry("gold", 0x1800, 0x800, 0x900, 0x800),
            self._entry("silver", 0x2000, 0x200, 0x1100, 150),
        ]
        banks = runtime_assets.plan_image_banks(entries)
        self.assertEqual(len(banks), 1)
        bank = banks[0]
        self.assertEqual(bank["size"], 0x1200)
        self.assertEqual([(m["symbol"], m["offset"], m["capacity"])
                          for m in bank["members"]],
                         [("base", 0x0, 0x800), ("gold", 0x800, 0x800),
                          ("silver", 0x1000, 0x200)])

    def test_vma_or_rom_discontinuity_starts_new_bank(self):
        entries = [
            self._entry("first", 0x1000, 0x800, 0x100),
            self._entry("second", 0x1800, 0x800, 0x900),
            # A different ROM region reuses the same VRAM (overlay levels).
            self._entry("overlay", 0x1000, 0x800, 0x5000),
            self._entry("plain", None, 0x200, 0x5800),
            self._entry("after_plain", 0x1800, 0x800, 0x5A00),
        ]
        banks = runtime_assets.plan_image_banks(entries)
        self.assertEqual([[m["symbol"] for m in b["members"]]
                          for b in banks],
                         [["first", "second"], ["overlay"],
                          ["plain"], ["after_plain"]])
        self.assertEqual([m["offset"] for m in banks[0]["members"]],
                         [0, 0x800])

    def test_invalid_capacity_and_bounds_fail_closed(self):
        with self.assertRaises(ValueError):
            runtime_assets.plan_image_banks([
                self._entry("zero", 0x1000, 0, 0, 0)])
        with self.assertRaises(ValueError):
            runtime_assets.plan_image_banks([
                self._entry("truncated", 0x1000, 0x100, 0, 0x101)])
        with self.assertRaises(ValueError):
            runtime_assets.plan_image_banks([
                self._entry("dup", 0x1000, 0x100, 0),
                self._entry("dup", 0x1100, 0x100, 0x100)])
        banks = runtime_assets.plan_image_banks([
            self._entry("base", 0x1000, 0x800, 0x100),
            self._entry("slot", 0x1800, 0x800, 0x900)])
        banks[0]["members"][1]["offset"] = 0x700  # overlapping member
        with self.assertRaises(ValueError):
            runtime_assets.validate_image_banks(banks)
        banks = runtime_assets.plan_image_banks([
            self._entry("base", 0x1000, 0x800, 0x100),
            self._entry("slot", 0x1800, 0x800, 0x900)])
        banks[0]["size"] = 0xF00  # member extends past bank end
        with self.assertRaises(ValueError):
            runtime_assets.validate_image_banks(banks)
        banks[0]["size"] = 0x1000  # trailing unassigned capacity
        del banks[0]["members"][1]
        with self.assertRaises(ValueError):
            runtime_assets.validate_image_banks(banks)
        # Single-condition discontinuities: contiguous VMA but ROM gap, and
        # contiguous ROM but VMA gap, must each break the bank.
        rom_gap = runtime_assets.plan_image_banks([
            self._entry("one", 0x1000, 0x100, 0x100),
            self._entry("two", 0x1100, 0x100, 0x300)])
        self.assertEqual([[m["symbol"] for m in b["members"]]
                          for b in rom_gap], [["one"], ["two"]])
        vma_gap = runtime_assets.plan_image_banks([
            self._entry("one", 0x1000, 0x100, 0x100),
            self._entry("two", 0x1200, 0x100, 0x200)])
        self.assertEqual([[m["symbol"] for m in b["members"]]
                          for b in vma_gap], [["one"], ["two"]])
        for bad_symbol in ("bad-name", "9start", "x y", "x/../y"):
            with self.assertRaises(ValueError):
                runtime_assets.plan_image_banks([
                    self._entry(bad_symbol, 0x1000, 0x100, 0)])


@unittest.skipUnless(ROM.is_file() and (STAGE / "assets" / "sssvnx_asset_table.json").is_file(),
                     "verified ROM or generated asset stage missing")
class RuntimeAssetGenerationTest(unittest.TestCase):
    def test_generator_outputs_are_payload_free_and_descriptors_consistent(self):
        with tempfile.TemporaryDirectory() as td:
            stage = pathlib.Path(td) / "stage"
            (stage / "assets").mkdir(parents=True)
            (stage / "src").mkdir()
            for rel in ("assets/assets.json", "rom/rom_assets.json"):
                src = STAGE / rel
                dst = stage / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_bytes(src.read_bytes())
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "gen_runtime_assets.py"),
                 "--sssv", str(PIN), "--rom", str(ROM), "--stage", str(stage),
                 "--table", str(stage / "rom" / "rom_assets.json"),
                 "--assets", str(stage / "assets" / "assets.json"),
                 "--groups", "all"],
                capture_output=True, text=True, timeout=180)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("SSSV_NATIVE_RUNTIME_ASSETS descriptors=", proc.stdout)
            meta = json.loads((stage / "assets" / "sssvnx_asset_table.json").read_text())
            self.assertEqual(meta["schema"], 1)
            self.assertGreater(meta["count"], 3000)
            names = [d["name"] for d in meta["descriptors"]]
            self.assertEqual(len(names), len(set(names)))
            kinds = {d["kind"] for d in meta["descriptors"]}
            self.assertTrue({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14} <= kinds)
            for path in audit.skeleton_paths(stage):
                self.assertTrue(path.is_file(), str(path))
                self.assertEqual(
                    audit.check_skeleton_text(str(path), path.read_text()),
                    [], str(path))
            table_text = (stage / "assets" / "sssvnx_asset_table.c").read_text()
            self.assertIn(f"g_sssvnx_asset_count = {meta['count']}u;", table_text)
            self.assertEqual(sum(1 for line in table_text.splitlines()
                                 if line.startswith('    { "')),
                             meta["count"])
            self.assertNotIn(".incbin", table_text)
            # Explicit terminal layout padding must remain present.
            term_text = (stage / "src" / "sssvnx_terminal_data_7C79C0.c").read_text()
            for pad in ("sssvnx_pad_0002[2]", "sssvnx_pad_0006[2]",
                        "sssvnx_pad_0009[3]", "sssvnx_pad_000D[3]"):
                self.assertIn(pad, term_text)
            desc_names = {d["name"] for d in meta["descriptors"]}
            self.assertTrue({"sssvnx_pad_0002", "sssvnx_pad_0006",
                             "sssvnx_pad_0009", "sssvnx_pad_000D"} <= desc_names)
            # The 15-image contiguous ROM block (wreck/Evo slot array) must be
            # one bank with aliases at the exact original VMA offsets so
            # linker section ordering cannot scramble adjacent slots.
            assets_text = (stage / "assets" / "sssvnx_game_assets.c").read_text()
            bank = next(b for b in meta["image_banks"]
                        if any(m["symbol"].startswith("img_D_0102F010_688E0_")
                               for m in b["members"]))
            self.assertEqual(bank["size"], 0x9240)
            self.assertIn(
                f"unsigned char {bank['bank']}[0x{bank['size']:X}];",
                assets_text)
            expected_slots = {
                "D_01029DD0_636A0": 0x0,
                "D_0102F010_688E0": 0x5240,
                "gold": 0x5A40,
                "bronze": 0x6240,
                "silver": 0x6A40,
                "D_01031010_6A8E0": 0x7240,
                "6B0E0": 0x7A40,
                "6B8E0": 0x8240,
                "6C0E0": 0x8A40,
            }
            seen_slots = set()
            for member in bank["members"]:
                sym = member["symbol"]
                key = next((k for k in expected_slots
                            if (f"img_{k}_" in sym or sym.startswith(f"img_{k}_"))),
                           None)
                if key is not None:
                    seen_slots.add(key)
                    self.assertEqual(member["offset"], expected_slots[key], sym)
                self.assertIn(
                    f".set {sym}, {bank['bank']} + 0x{member['offset']:X}",
                    assets_text)
            self.assertEqual(seen_slots, set(expected_slots),
                             "all expected contiguous image slots present")
            # Deterministic regeneration matches the staged generated outputs.
            for rel in ("assets/sssvnx_asset_table.c",
                        "assets/sssvnx_asset_table.json",
                        "assets/sssvnx_game_assets.c",
                        "src/sssvnx_terminal_data_7C79C0.c",
                        "src/sssvnx_runtime_data.c"):
                self.assertEqual((stage / rel).read_bytes(),
                                 (STAGE / rel).read_bytes(), rel)

    def test_generator_rejects_empty_overlay2_group_entry(self):
        with tempfile.TemporaryDirectory() as td:
            stage = pathlib.Path(td) / "stage"
            (stage / "assets").mkdir(parents=True)
            (stage / "src").mkdir()
            for rel in ("assets/assets.json", "rom/rom_assets.json"):
                dst = stage / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_bytes((STAGE / rel).read_bytes())
            for groups in (",", " , ", "independent,"):
                with self.subTest(groups=groups):
                    proc = subprocess.run(
                        [sys.executable, str(TOOLS / "gen_runtime_assets.py"),
                         "--sssv", str(PIN), "--rom", str(ROM),
                         "--stage", str(stage),
                         "--table", str(stage / "rom" / "rom_assets.json"),
                         "--assets", str(stage / "assets" / "assets.json"),
                         "--groups", groups],
                        capture_output=True, text=True, timeout=180)
                    self.assertNotEqual(proc.returncode, 0)
                    self.assertIn("empty overlay2 group", proc.stderr)
                    self.assertFalse(
                        (stage / "assets" / "sssvnx_asset_table.c").exists())

    def test_generator_rejects_rom_hash_mismatch_before_writing(self):
        with tempfile.TemporaryDirectory() as td:
            stage = pathlib.Path(td) / "stage"
            (stage / "assets").mkdir(parents=True)
            for rel in ("assets/assets.json", "rom/rom_assets.json"):
                dst = stage / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_bytes((STAGE / rel).read_bytes())
            table = json.loads((stage / "rom" / "rom_assets.json").read_text())
            table["rom"]["sha256"] = "0" * 64
            (stage / "rom" / "rom_assets.json").write_text(json.dumps(table))
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "gen_runtime_assets.py"),
                 "--sssv", str(PIN), "--rom", str(ROM), "--stage", str(stage),
                 "--table", str(stage / "rom" / "rom_assets.json"),
                 "--assets", str(stage / "assets" / "assets.json"),
                 "--groups", "all"],
                capture_output=True, text=True, timeout=180)
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn("SHA-256", proc.stderr)
            self.assertFalse((stage / "assets" / "sssvnx_asset_table.c").exists())
            self.assertFalse((stage / "src" / "sssvnx_terminal_data_7C79C0.c").exists())

    def test_payload_anchor_scanner_finds_injected_payload(self):
        meta = json.loads((STAGE / "assets" / "sssvnx_asset_table.json").read_text())
        rom = ROM.read_bytes()
        anchors = audit.build_anchors(meta, rom)
        self.assertGreater(len(anchors), 50)
        anchor_kinds = {name.split("#")[0] for name, _ in anchors}
        self.assertGreater(len(anchor_kinds), 50)
        self.assertEqual(audit.scan_blob(b"clean binary blob" * 100, anchors), [])
        name, chunk = anchors[0]
        hits = audit.scan_blob(b"prefix" + chunk + b"suffix", anchors)
        self.assertEqual(hits and hits[0][0], name)
        decoded_names = {meta["descriptors"][i]["name"] for i in range(len(meta["descriptors"]))}
        self.assertTrue(any(kind == 12 for kind in
                            {d["kind"] for d in meta["descriptors"]}))

    def test_real_artifact_audit_when_available(self):
        nro = BUILD / "sssv-nx.nro"
        elf = BUILD / "native" / "sssvnx-native.elf"
        map_path = BUILD / "sssvnx-native.map"
        objects = BUILD / "native" / "CMakeFiles"
        if not (nro.is_file() and elf.is_file() and map_path.is_file()):
            self.skipTest("current native build artifacts not available")
        pos_nro = OLD_BUILD / "sssv-nx.nro"
        pos_elf = OLD_BUILD / "native" / "sssvnx-native.elf"
        result = audit.audit(
            STAGE, elf, nro, map_path,
            STAGE / "assets" / "sssvnx_asset_table.json", ROM,
            pos_nro if pos_nro.is_file() else None,
            pos_elf if pos_elf.is_file() else None,
            object_root=objects)
        self.assertEqual(result["errors"], [])
        self.assertGreater(result["anchors"], 50)
        self.assertEqual(result["nro_hits"], 0)
        self.assertEqual(result["elf_hits"], 0)
        self.assertEqual(result["object_hits"], 0)
        if pos_nro.is_file():
            self.assertGreater(result["positive_control_hits"], 0)


if __name__ == "__main__":
    unittest.main()
