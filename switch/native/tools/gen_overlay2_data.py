#!/usr/bin/env python3
"""Generate typed writable C definitions for Overlay-2 residual data groups.

All regions are verified against the pinned mkst/sssv Splat assembly, the
YAML/ld ownership metadata, the verified local ROM, and the current build's
rom_assets.json segment map (the same table consumed by gen_dan_data.py).
Nothing is written outside --out-dir/--manifest; no ROM-derived content is
embedded in this tool.

Batches (the final build emits all; --groups allows isolated ON relinks):
  gorilla      asm/data/sssv/animals/gorilla.data.s (20 names)
  pose         remaining 56 pose names across animals/rabbit/o707310
  independent  31 resolved names + verified unreferenced D_803A5590 table
  particles    overlay2_6DCA10 tables/views; D_803A231C is staged to a field access
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import sys
from pathlib import Path

_TOOLS_DIR = str(Path(__file__).resolve().parent)
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)
from gen_standalone_data import parse_asm_region

ELEM_SIZES = {
    "u8": 1, "s16": 2, "u16": 2, "s32": 4, "f32": 4,
    "struct077": 6, "struct098": 8, "struct099": 24,
}
CTYPES = {
    "u8": "u8", "s16": "s16", "u16": "u16", "s32": "s32", "f32": "f32",
    "struct077": "struct077", "struct098": "struct098", "struct099": "struct099",
}
NATURAL_ALIGN = {
    "u8": 1, "s16": 2, "u16": 2, "s32": 4, "f32": 4,
    "struct077": 2, "struct098": 4, "struct099": 2,
}

REGION_DEFS = {
    "gorilla": dict(
        asm="asm/data/sssv/animals/gorilla.data.s", rom=0x7C69E0,
        vram=0x803B5330, size=0x280, yaml="sssv/animals/gorilla"),
    "kangaroo": dict(
        asm="asm/data/sssv/animals/kangaroo.data.s", rom=0x7C62E0,
        vram=0x803B4C30, size=0x300, yaml="sssv/animals/kangaroo"),
    "polar_bear": dict(
        asm="asm/data/sssv/animals/polar_bear.data.s", rom=0x7C5900,
        vram=0x803B4250, size=0x2D0, yaml="sssv/animals/polar_bear"),
    "vulture": dict(
        asm="asm/data/sssv/animals/vulture.data.s", rom=0x7C5FE0,
        vram=0x803B4930, size=0xF0, yaml="sssv/animals/vulture"),
    "walrus": dict(
        asm="asm/data/sssv/animals/walrus.data.s", rom=0x7C65F0,
        vram=0x803B4F40, size=0x220, yaml="sssv/animals/walrus"),
    "scorpion": dict(
        asm="asm/data/sssv/animals/scorpion.data.s", rom=0x7C6810,
        vram=0x803B5160, size=0x1D0, yaml="sssv/animals/scorpion"),
    "evo": dict(
        asm="asm/data/sssv/animals/evo.data.s", rom=0x7C74E0,
        vram=0x803B5E30, size=0x1D0, yaml="sssv/animals/evo"),
    "rabbit": dict(
        asm="asm/data/sssv/animals/rabbit.data.s", rom=0x7B6A90,
        vram=0x803A53E0, size=0x140, yaml="sssv/animals/rabbit"),
    "o707310": dict(
        asm="asm/data/overlay2_707310.data.s", rom=0x7B6980,
        vram=0x803A52D0, size=0x110, yaml="overlay2_707310"),
    "o716900": dict(
        asm="asm/data/overlay2_716900.data.s", rom=0x7B6C10,
        vram=0x803A5560, size=0x20, yaml="overlay2_716900"),
    "o716900_data": dict(
        asm="asm/data/overlay2_716900_data.data.s", rom=0x7B5E60,
        vram=0x803A47B0, size=0x110, yaml="overlay2_716900_data"),
    "o716900_cont": dict(
        asm="asm/data/overlay2_716900_cont.data.s", rom=0x7B6C40,
        vram=0x803A5590, size=0x120, yaml="overlay2_716900_cont"),
    "7B7C80": dict(
        asm="asm/data/7B7C80.data.s", rom=0x7B7C80,
        vram=0x803A65D0, size=0x6F0, yaml=None),
    "o725D10": dict(
        asm="asm/data/overlay2_725D10.data.s", rom=0x7B99F0,
        vram=0x803A8340, size=0x10, yaml="overlay2_725D10"),
    "2CB20": dict(
        asm="asm/data/2CB20.data.s", rom=0x2CB20,
        vram=0x80151420, size=0x10, yaml=None),
    "o6DCA10": dict(
        asm="asm/data/overlay2_6DCA10.data.s", rom=0x7B3260,
        vram=0x803A1BB0, size=0x11E0, yaml="overlay2_6DCA10"),
}

OUTPUT_FILES = {
    "gorilla": ["sssvnx_gorilla_data.c"],
    "pose": [
        "sssvnx_pose_707310.c", "sssvnx_pose_rabbit.c",
        "sssvnx_pose_kangaroo.c", "sssvnx_pose_polar_bear.c",
        "sssvnx_pose_scorpion.c", "sssvnx_pose_evo.c",
        "sssvnx_pose_vulture.c", "sssvnx_pose_walrus.c",
    ],
    "independent": [
        "sssvnx_independent_polar_bear.c",
        "sssvnx_independent_707310.c",
        "sssvnx_independent_scorpion_a.c",
        "sssvnx_independent_scorpion_b.c",
        "sssvnx_independent_evo.c",
        "sssvnx_independent_716900.c",
        "sssvnx_independent_716900_data.c",
        "sssvnx_independent_716900_cont.c",
        "sssvnx_independent_7B7C80.c",
        "sssvnx_independent_725D10.c",
        "sssvnx_independent_2CB20.c",
    ],
    "particles": ["sssvnx_particle_data.c"],
}
ALL_OUTPUTS = [f for group in ("gorilla", "pose", "independent", "particles")
               for f in OUTPUT_FILES[group]]


def _fail(message):
    raise ValueError(message)


def _sha256(data):
    return hashlib.sha256(data).hexdigest().upper()


def _yaml_entries(text):
    entries = []
    for line_no, raw in enumerate(text.splitlines(), 1):
        m = re.match(r"^\s*-\s*\[(.*?)\]", raw)
        if not m:
            continue
        parts = [p.strip() for p in m.group(1).split(",")]
        if len(parts) < 2:
            continue
        try:
            offset = int(parts[0], 0)
        except ValueError:
            continue
        entries.append((line_no, offset, parts[1],
                        parts[2] if len(parts) > 2 else ""))
    return entries


def verify_region_metadata(sssv_root, key, region):
    root = Path(sssv_root)
    yaml_path = root / "sssv.us.yaml"
    ld_path = root / "sssv.us.ld"
    if not yaml_path.is_file() or not ld_path.is_file():
        _fail(f"{key}: missing pinned sssv.us.yaml or sssv.us.ld")
    entries = _yaml_entries(yaml_path.read_text(encoding="utf-8", errors="replace"))
    matches = [(i, e) for i, e in enumerate(entries) if e[1] == region["rom"]]
    if len(matches) != 1:
        _fail(f"{key}: expected one YAML entry at 0x{region['rom']:X}, got {len(matches)}")
    idx, (line_no, _off, kind, path) = matches[0]
    if kind not in ("data", ".data"):
        _fail(f"{key}: YAML entry line {line_no} type {kind!r} is not data")
    if idx + 1 >= len(entries):
        _fail(f"{key}: YAML entry has no following boundary")
    next_line, next_off, _nk, _np = entries[idx + 1]
    if next_off != region["rom"] + region["size"]:
        _fail(
            f"{key}: YAML next boundary line {next_line} is 0x{next_off:X}, "
            f"expected 0x{region['rom'] + region['size']:X}")
    if region.get("yaml") is not None and path != region["yaml"]:
        _fail(f"{key}: YAML owner {path!r} != {region['yaml']!r}")
    ld_text = ld_path.read_text(encoding="utf-8", errors="replace")
    obj = f"build/{region['asm']}.o(.data*);"
    if ld_text.count(obj) != 1:
        _fail(f"{key}: ld script must reference {obj} exactly once")
    pos = ld_text.find(obj)
    before = ld_text[max(0, pos - 220):pos]
    if "_data__s" not in before or "= .;" not in before:
        _fail(f"{key}: ld object {obj} has no preceding _data__s boundary")


def load_rom(rom_path, table_path):
    rom = Path(rom_path).read_bytes()
    table = json.loads(Path(table_path).read_text(encoding="utf-8"))
    meta = table.get("rom")
    if not isinstance(meta, dict) or "sha256" not in meta:
        _fail("rom_assets.json is missing verified ROM metadata")
    if _sha256(rom) != str(meta["sha256"]).upper():
        _fail("ROM SHA-256 disagrees with rom_assets.json")
    if "size" in meta and len(rom) != int(meta["size"]):
        _fail("ROM size disagrees with rom_assets.json")
    return rom, table


def verify_rom_region(rom, table, key, region, raw):
    rom_start = region["rom"]
    rom_end = rom_start + region["size"]
    if bytes(raw) != rom[rom_start:rom_end]:
        _fail(f"{key}: parsed asm bytes differ from verified ROM slice")
    matched = None
    for seg in table.get("segments", []):
        start = seg.get("start")
        end = seg.get("end")
        vram = seg.get("vram")
        if not all(isinstance(v, int) for v in (start, end, vram)):
            continue
        if start <= rom_start and rom_end <= end:
            if vram + (rom_start - start) != region["vram"]:
                _fail(
                    f"{key}: segment {seg.get('symbol')} VRAM relation mismatch "
                    f"(0x{vram + rom_start - start:X} != 0x{region['vram']:X})")
            matched = seg
            break
    if matched is None:
        _fail(f"{key}: region [0x{rom_start:X},0x{rom_end:X}) not in a ROM segment")


def parse_regions(sssv_root, rom, table):
    parsed = {}
    for key, region in REGION_DEFS.items():
        asm_path = Path(sssv_root) / region["asm"]
        if not asm_path.is_file():
            _fail(f"{key}: missing pinned asm {asm_path}")
        verify_region_metadata(sssv_root, key, region)
        result = parse_asm_region(
            asm_path.read_text(encoding="utf-8", errors="replace"),
            region["rom"], region["vram"], region["size"])
        verify_rom_region(rom, table, key, region, result["raw"])
        parsed[key] = {
            "raw": result["raw"],
            "labels": result["labels"],
            "label_order": result["label_order"],
            "directives": result["directives"],
            "sha256": _sha256(result["raw"]),
        }
    return parsed


class ModelBuilder:
    def __init__(self, regions):
        self.regions = regions
        self.chunks = []
        self.symbols = {}
        self.aliases = []
        self.overlaps = []

    def raw(self, key):
        return self.regions[key]["raw"]

    def labels(self, key):
        return self.regions[key]["labels"]

    def span_to_next_label(self, key, name):
        labels = self.labels(key)
        if name not in labels:
            _fail(f"{key}: missing label {name}")
        offset = labels[name]
        order = sorted(labels.items(), key=lambda kv: kv[1])
        end = REGION_DEFS[key]["size"]
        seen = False
        for other, other_off in order:
            if other == name:
                seen = True
                continue
            if seen and other_off > offset:
                end = other_off
                break
        return end - offset

    def add_symbol(self, key, name, kind, dims, *, offset=None, align=None,
                   note=""):
        if kind not in ELEM_SIZES:
            _fail(f"unknown kind {kind}")
        labels = self.labels(key)
        if name not in labels:
            _fail(f"{key}: symbol {name} is not a pinned dlabel")
        source_offset = labels[name]
        if offset is not None and source_offset != offset:
            _fail(f"{key}: {name} offset 0x{source_offset:X} != expected 0x{offset:X}")
        if name in self.symbols or any(a["name"] == name for a in self.aliases):
            _fail(f"duplicate symbol {name}")
        product = 1
        for d in dims:
            if not isinstance(d, int) or d <= 0:
                _fail(f"{key}: {name} bad dimension {dims}")
            product *= d
        size = ELEM_SIZES[kind] * product
        alignment = NATURAL_ALIGN[kind] if align is None else align
        if alignment < 1 or alignment & (alignment - 1):
            _fail(f"{key}: {name} invalid alignment {alignment}")
        if source_offset + size > REGION_DEFS[key]["size"]:
            _fail(f"{key}: {name} exceeds region")
        spec = {
            "name": name, "region": key, "kind": kind, "dims": list(dims),
            "size": size, "alignment": alignment,
            "source_offset": source_offset, "note": note,
        }
        self.symbols[name] = spec
        return spec

    def add_chunk(self, out_file, chunk_id, region_key, start, end, group,
                  names, *, overlap=None, notes=""):
        region = REGION_DEFS[region_key]
        if out_file not in OUTPUT_FILES[group]:
            _fail(f"{chunk_id}: output {out_file} not registered for {group}")
        if not (0 <= start < end <= region["size"]):
            _fail(f"{chunk_id}: invalid range [{start:#x},{end:#x})")
        specs = []
        for name in names:
            if name not in self.symbols:
                _fail(f"{chunk_id}: unknown symbol {name}")
            spec = self.symbols[name]
            if spec["region"] != region_key:
                _fail(f"{chunk_id}: symbol {name} wrong region")
            if not (start <= spec["source_offset"] and
                    spec["source_offset"] + spec["size"] <= end):
                _fail(f"{chunk_id}: symbol {name} outside chunk")
            specs.append(spec)
        specs.sort(key=lambda s: s["source_offset"])
        for spec in specs:
            rel = spec["source_offset"] - start
            if rel % spec["alignment"]:
                _fail(
                    f"{chunk_id}: symbol {spec['name']} offset 0x{rel:X} is "
                    f"not aligned to {spec['alignment']}")
        for a, c in zip(specs, specs[1:]):
            if a["source_offset"] + a["size"] > c["source_offset"]:
                _fail(f"{chunk_id}: symbols {a['name']} and {c['name']} overlap")
        self.chunks.append({
            "out_file": out_file, "id": chunk_id, "region": region_key,
            "start": start, "end": end, "group": group, "symbols": specs,
            "overlap": overlap or [], "notes": notes,
        })

    def add_alias(self, out_file, name, region_key, target_name, target_delta,
                  kind, *, note=""):
        labels = self.labels(region_key)
        if name not in labels:
            _fail(f"alias {name} missing from pinned labels")
        expected_off = self.symbols[target_name]["source_offset"] + target_delta
        if labels[name] != expected_off:
            _fail(
                f"alias {name}: label offset 0x{labels[name]:X} != target+delta "
                f"0x{expected_off:X}")
        size = ELEM_SIZES[kind]
        self.aliases.append({
            "out_file": out_file, "name": name, "region": region_key,
            "target": target_name, "delta": target_delta, "kind": kind,
            "size": size, "source_offset": labels[name], "note": note,
        })


def add_pose_triple(builder, key, label, src_name, dst_name, len_name,
                    pose_names, root_kind, *, note=""):
    labels = builder.labels(key)
    raw = builder.raw(key)
    for name in (src_name, dst_name, len_name):
        if name not in labels:
            _fail(f"{key}/{label}: missing label {name}")
    src_off = labels[src_name]
    dst_off = labels[dst_name]
    src_raw = raw[src_off:]
    dst_raw = raw[dst_off:]
    n = None
    terminator = None
    for i in range(min(len(src_raw), len(dst_raw))):
        if src_raw[i] == dst_raw[i]:
            n = i
            terminator = (src_raw[i], dst_raw[i])
            break
    if n is None:
        _fail(f"{key}/{label}: no source/destination terminator")
    if n + 1 > len(src_raw) or n + 1 > len(dst_raw):
        _fail(f"{key}/{label}: truncated joint arrays")
    for tag, arr in (("src", src_raw[:n]), ("dst", dst_raw[:n])):
        for j, value in enumerate(arr):
            if value >= 34:
                _fail(f"{key}/{label}: {tag}[{j}]={value} outside 34 joints")
    src_span = builder.span_to_next_label(key, src_name)
    dst_span = builder.span_to_next_label(key, dst_name)
    len_span = builder.span_to_next_label(key, len_name)
    if n + 1 > src_span or n + 1 > dst_span:
        _fail(f"{key}/{label}: source/destination span truncated")
    if 2 * n > len_span:
        _fail(f"{key}/{label}: length array too short for {n} entries")
    builder.add_symbol(key, src_name, "u8", [n + 1],
                       note=f"joint pair source {label}; terminator at {n}")
    builder.add_symbol(key, dst_name, "u8", [n + 1],
                       note=f"joint pair destination {label}; terminator at {n}")
    builder.add_symbol(key, len_name, "s16", [n],
                       note=f"segment lengths {label}; N={n}")
    root_s16 = 3 if root_kind else 0
    for pname in pose_names:
        if isinstance(pname, tuple):
            pregion, pname = pname
        else:
            pregion = key
        if pname not in builder.labels(pregion):
            _fail(f"{key}/{label}: missing pose {pname} in {pregion}")
        pspan = builder.span_to_next_label(pregion, pname)
        needed = root_s16 + 2 * n
        if needed * 2 > pspan:
            _fail(f"{key}/{label}: pose {pname} span {pspan} < needed {needed * 2}")
        builder.add_symbol(
            pregion, pname, "s16", [needed],
            note=f"pose stream {label} N={n} root={root_s16 // 3 if root_s16 else 0}")
    return n


def build_model(regions):
    b = ModelBuilder(regions)

    # Gorilla: 20 names (2 triples + 14 streams; 3 struct076 cast streams).
    add_pose_triple(
        b, "gorilla", "gorilla670",
        "D_803B5330_7C69E0", "D_803B5344_7C69F4", "D_803B5358_7C6A08",
        ["D_803B5378_7C6A28", "D_803B53C0_7C6A70",
         "D_803B5408_7C6AB8", "D_803B5450_7C6B00"], True)
    add_pose_triple(
        b, "gorilla", "gorilla7C4",
        "D_803B5498_7C6B48", "D_803B54A0_7C6B50", "D_803B54A8_7C6B58",
        ["D_803B54B4_7C6B64", "D_803B54CC_7C6B7C", "D_803B54E4_7C6B94",
         "D_803B54FC_7C6BAC", "D_803B5514_7C6BC4", "D_803B552C_7C6BDC",
         "D_803B5544_7C6BF4", "D_803B555C_7C6C0C", "D_803B5574_7C6C24",
         "D_803B558C_7C6C3C"], False,
        note="overlay2_7312E0 struct076[] declarations staged to s16[]")
    b.add_chunk(
        "sssvnx_gorilla_data.c", "gorilla", "gorilla", 0x0, 0x280,
        "gorilla", [n for n in [
            "D_803B5330_7C69E0", "D_803B5344_7C69F4", "D_803B5358_7C6A08",
            "D_803B5378_7C6A28", "D_803B53C0_7C6A70", "D_803B5408_7C6AB8",
            "D_803B5450_7C6B00", "D_803B5498_7C6B48", "D_803B54A0_7C6B50",
            "D_803B54A8_7C6B58", "D_803B54B4_7C6B64", "D_803B54CC_7C6B7C",
            "D_803B54E4_7C6B94", "D_803B54FC_7C6BAC", "D_803B5514_7C6BC4",
            "D_803B552C_7C6BDC", "D_803B5544_7C6BF4", "D_803B555C_7C6C0C",
            "D_803B5574_7C6C24", "D_803B558C_7C6C3C"]],
        notes="Gorilla region; 12-byte tail after D_803B558C is explicit padding")

    # Remaining pose groups (56 names).
    add_pose_triple(
        b, "o707310", "rabbitA",
        "D_803A5340_7B69F0", "D_803A534C_7B69FC", "D_803A5358_7B6A08",
        ["D_803A536C_7B6A1C", "D_803A5398_7B6A48"], True)
    add_pose_triple(
        b, "o707310", "rabbitB",
        "D_803A53C4_7B6A74", "D_803A53CC_7B6A7C", "D_803A53D4_7B6A84",
        [("rabbit", "D_803A53E0_7B6A90"), ("rabbit", "D_803A53FC_7B6AAC")],
        True, note="rabbit.c scalar struct077 declarations staged to s16[]")
    add_pose_triple(
        b, "kangaroo", "kangarooA",
        "D_803B4C30_7C62E0", "D_803B4C40_7C62F0", "D_803B4C50_7C6300",
        ["D_803B4C70_7C6320", "D_803B4CB4_7C6364"], True)
    add_pose_triple(
        b, "kangaroo", "kangarooB",
        "D_803B4CF8_7C63A8", "D_803B4D04_7C63B4", "D_803B4D10_7C63C0",
        ["D_803B4D24_7C63D4", "D_803B4D54_7C6404"], True)
    add_pose_triple(
        b, "kangaroo", "desert_fox",
        "D_803B4E78_7C6528", "D_803B4E84_7C6534", "D_803B4E90_7C6540",
        ["D_803B4EA4_7C6554", "D_803B4ED0_7C6580", "D_803B4EFC_7C65AC"], True,
        note="desert_fox share kangaroo asm region; YAML split is commented out")
    add_pose_triple(
        b, "polar_bear", "polarA",
        "D_803B43A0_7C5A50", "D_803B43B0_7C5A60", "D_803B43C0_7C5A70",
        ["D_803B43D8_7C5A88", "D_803B4410_7C5AC0"], True)
    add_pose_triple(
        b, "polar_bear", "polarB",
        "D_803B4448_7C5AF8", "D_803B4458_7C5B08", "D_803B4468_7C5B18",
        ["D_803B4480_7C5B30", "D_803B44B8_7C5B68"], True)
    add_pose_triple(
        b, "vulture", "vulture",
        "D_803B4930_7C5FE0", "D_803B4944_7C5FF4", "D_803B4958_7C6008",
        ["D_803B497C_7C602C", "D_803B49CC_7C607C"], True)
    add_pose_triple(
        b, "walrus", "walrus",
        "D_803B5028_7C66D8", "D_803B5034_7C66E4", "D_803B5040_7C66F0",
        ["D_803B5054_7C6704", "D_803B5080_7C6730"], True)
    add_pose_triple(
        b, "scorpion", "scorpion",
        "D_803B51D4_7C6884", "D_803B51EC_7C689C", "D_803B5204_7C68B4",
        ["D_803B5234_7C68E4", "D_803B5298_7C6948"], True,
        note="scorpion.c D_803B5298 staged u8[] -> s16[]")
    add_pose_triple(
        b, "evo", "evo",
        "D_803B5F18_7C75C8", "D_803B5F2C_7C75DC", "D_803B5F40_7C75F0",
        ["D_803B5F64_7C7614", "D_803B5FB0_7C7660"], True)

    b.add_chunk(
        "sssvnx_pose_707310.c", "pose_707310", "o707310", 0x70, 0x110,
        "pose", [
            "D_803A5340_7B69F0", "D_803A534C_7B69FC", "D_803A5358_7B6A08",
            "D_803A536C_7B6A1C", "D_803A5398_7B6A48",
            "D_803A53C4_7B6A74", "D_803A53CC_7B6A7C", "D_803A53D4_7B6A84"],
        notes="8 Rabbit pose inputs inside overlay2_707310 data region")
    b.add_chunk(
        "sssvnx_pose_rabbit.c", "pose_rabbit", "rabbit", 0x0, 0x140,
        "pose", ["D_803A53E0_7B6A90", "D_803A53FC_7B6AAC"],
        notes="2 Rabbit pose streams; 0x10A-byte tail after D_803A53FC is padding")
    b.add_chunk(
        "sssvnx_pose_kangaroo.c", "pose_kangaroo", "kangaroo", 0x0, 0x300,
        "pose", [
            "D_803B4C30_7C62E0", "D_803B4C40_7C62F0", "D_803B4C50_7C6300",
            "D_803B4C70_7C6320", "D_803B4CB4_7C6364",
            "D_803B4CF8_7C63A8", "D_803B4D04_7C63B4", "D_803B4D10_7C63C0",
            "D_803B4D24_7C63D4", "D_803B4D54_7C6404",
            "D_803B4E78_7C6528", "D_803B4E84_7C6534", "D_803B4E90_7C6540",
            "D_803B4EA4_7C6554", "D_803B4ED0_7C6580", "D_803B4EFC_7C65AC"],
        notes="Kangaroo + Desert Fox shared region; unlabeled tails explicit padding")
    b.add_chunk(
        "sssvnx_pose_polar_bear.c", "pose_polar_bear", "polar_bear", 0x150,
        0x2D0, "pose", [
            "D_803B43A0_7C5A50", "D_803B43B0_7C5A60", "D_803B43C0_7C5A70",
            "D_803B43D8_7C5A88", "D_803B4410_7C5AC0",
            "D_803B4448_7C5AF8", "D_803B4458_7C5B08", "D_803B4468_7C5B18",
            "D_803B4480_7C5B30", "D_803B44B8_7C5B68"],
        notes="Pose half of Polar Bear region; 50-byte tail after last pose padding")
    b.add_chunk(
        "sssvnx_pose_scorpion.c", "pose_scorpion", "scorpion", 0x74, 0x19C,
        "pose", [
            "D_803B51D4_7C6884", "D_803B51EC_7C689C", "D_803B5204_7C68B4",
            "D_803B5234_7C68E4", "D_803B5298_7C6948"])
    b.add_chunk(
        "sssvnx_pose_evo.c", "pose_evo", "evo", 0xE8, 0x1D0, "pose", [
            "D_803B5F18_7C75C8", "D_803B5F2C_7C75DC", "D_803B5F40_7C75F0",
            "D_803B5F64_7C7614", "D_803B5FB0_7C7660"])
    b.add_chunk(
        "sssvnx_pose_vulture.c", "pose_vulture", "vulture", 0x0, 0xF0,
        "pose", [
            "D_803B4930_7C5FE0", "D_803B4944_7C5FF4", "D_803B4958_7C6008",
            "D_803B497C_7C602C", "D_803B49CC_7C607C"])
    b.add_chunk(
        "sssvnx_pose_walrus.c", "pose_walrus", "walrus", 0x0, 0x220, "pose",
        ["D_803B5028_7C66D8", "D_803B5034_7C66E4", "D_803B5040_7C66F0",
         "D_803B5054_7C6704", "D_803B5080_7C6730"],
        notes="0xE8-byte leading zeros preserved as padding; 182-byte tail padding")

    # Independent non-particle symbols.
    # Polar Bear independent half [0, 0x150).
    b.add_symbol("polar_bear", "D_803B4250_7C5900", "struct077", [8], offset=0x0)
    b.add_symbol("polar_bear", "D_803B4280_7C5930", "struct077", [8], offset=0x30)
    b.add_symbol("polar_bear", "D_803B42B0_7C5960", "struct077", [22], offset=0x60,
                 note="22 s16 triples; 4-byte zero alignment pad follows")
    b.add_symbol("polar_bear", "D_803B4338_7C59E8", "f32", [16], offset=0xE8)
    b.add_symbol("polar_bear", "D_803B4378_7C5A28", "f32", [10], offset=0x128)
    b.add_chunk(
        "sssvnx_independent_polar_bear.c", "ind_polar_bear", "polar_bear",
        0x0, 0x150, "independent", [
            "D_803B4250_7C5900", "D_803B4280_7C5930", "D_803B42B0_7C5960",
            "D_803B4338_7C59E8", "D_803B4378_7C5A28"])

    # Scorpion independent halves.
    b.add_symbol("scorpion", "D_803B5160_7C6810", "struct077", [8], offset=0x0)
    b.add_symbol("scorpion", "D_803B5190_7C6840", "struct077", [8], offset=0x30)
    b.add_symbol("scorpion", "D_803B51C0_7C6870", "struct077", [3], offset=0x60)
    b.add_symbol("scorpion", "D_803B52FC_7C69AC", "s16", [20], offset=0x19C,
                 note="i<20 reachable in func_80378B84 loop; 12-byte zero pad")
    b.add_chunk(
        "sssvnx_independent_scorpion_a.c", "ind_scorpion_a", "scorpion", 0x0,
        0x74, "independent", [
            "D_803B5160_7C6810", "D_803B5190_7C6840", "D_803B51C0_7C6870"])
    b.add_chunk(
        "sssvnx_independent_scorpion_b.c", "ind_scorpion_b", "scorpion",
        0x19C, 0x1D0, "independent", ["D_803B52FC_7C69AC"])

    # Evo independent half [0, 0xE8).
    b.add_symbol("evo", "D_803B5E30_7C74E0", "struct077", [8], offset=0x0)
    b.add_symbol("evo", "D_803B5E60_7C7510", "struct077", [8], offset=0x30)
    b.add_symbol("evo", "D_803B5E90_7C7540", "struct077", [3], offset=0x60)
    b.add_symbol("evo", "D_803B5EA4_7C7554", "struct077", [8], offset=0x74)
    b.add_symbol("evo", "D_803B5ED4_7C7584", "struct077", [8], offset=0xA4)
    b.add_symbol("evo", "D_803B5F04_7C75B4", "struct077", [3], offset=0xD4)
    b.add_chunk(
        "sssvnx_independent_evo.c", "ind_evo", "evo", 0x0, 0xE8,
        "independent", [
            "D_803B5E30_7C74E0", "D_803B5E60_7C7510", "D_803B5E90_7C7540",
            "D_803B5EA4_7C7554", "D_803B5ED4_7C7584", "D_803B5F04_7C75B4"])

    # overlay2_707310 independent objects.
    b.add_symbol("o707310", "D_803A52D0_7B6980", "u8", [], offset=0x0,
                 note="mutable u8 counter; 3-byte padding follows")
    b.add_symbol("o707310", "D_803A52D4_7B6984", "s16", [], offset=0x4,
                 note="mutable s16 countdown; 18-byte remaining label bytes padding")
    b.add_symbol("o707310", "D_803A52E8_7B6998", "s32", [18], offset=0x18,
                 note="18 raw s32 words; staged consumers emulate the N64 BE "
                      "over-read of elements 18/19 into D5330/zero padding")
    b.add_symbol("o707310", "D_803A5330_7B69E0", "s16", [], offset=0x60,
                 note="mutable s16 counter immediately after the 18-word table")
    b.add_chunk(
        "sssvnx_independent_707310.c", "ind_707310", "o707310", 0x0, 0x70,
        "independent", [
            "D_803A52D0_7B6980", "D_803A52D4_7B6984", "D_803A52E8_7B6998",
            "D_803A5330_7B69E0"],
        notes="D52E8[18] + D5330 + 14-byte zero pad preserve the original "
              "layout without overlapping C objects")

    # overlay2_716900 regions.
    for i, (name, off) in enumerate((
            ("D_803A5560_7B6C10", 0x0), ("D_803A5568_7B6C18", 0x8),
            ("D_803A5570_7B6C20", 0x10), ("D_803A5578_7B6C28", 0x18))):
        b.add_symbol("o716900", name, "s16", [4], offset=off)
    b.add_chunk(
        "sssvnx_independent_716900.c", "ind_716900", "o716900", 0x0, 0x20,
        "independent", [
            "D_803A5560_7B6C10", "D_803A5568_7B6C18",
            "D_803A5570_7B6C20", "D_803A5578_7B6C28"])
    b.add_symbol("o716900_data", "D_803A47F4_7B5EA4", "u8", [68], offset=0x44,
                 note="animal-type indexed u8[68] (types 0..67); tail 136 bytes padding")
    b.add_chunk(
        "sssvnx_independent_716900_data.c", "ind_716900_data", "o716900_data",
        0x0, 0x110, "independent", ["D_803A47F4_7B5EA4"],
        notes="0x44 leading bytes (unreferenced D47B0 table) + 0x88 tail padding")
    b.add_symbol("o716900_cont", "D_803A5590_7B6C40", "s32", [72], offset=0x0,
                 note="72-word symmetric table matching disabled C initializer")
    b.add_chunk(
        "sssvnx_independent_716900_cont.c", "ind_716900_cont",
        "o716900_cont", 0x0, 0x120, "independent",
        ["D_803A5590_7B6C40"])

    # 7B7C80 sound tables.
    b.add_symbol("7B7C80", "D_803A65D0_7B7C80", "s16", [88], offset=0x0,
                 note="animal sound ids; 68 defined types + sentinel tail")
    b.add_symbol("7B7C80", "D_803A6680_7B7D30", "s16", [88], offset=0xB0,
                 note="animal sound volumes")
    b.add_symbol("7B7C80", "D_803A6730_7B7DE0", "s16", [352], offset=0x160,
                 note="sound max distances; 352 sound ids (last zero)")
    b.add_symbol("7B7C80", "D_803A69F0_7B80A0", "s16", [352], offset=0x420,
                 note="sound active counts; 352 entries + 16-byte zero pad to 0x7B8370")
    b.add_chunk(
        "sssvnx_independent_7B7C80.c", "ind_7B7C80", "7B7C80", 0x0, 0x6F0,
        "independent", [
            "D_803A65D0_7B7C80", "D_803A6680_7B7D30",
            "D_803A6730_7B7DE0", "D_803A69F0_7B80A0"],
        notes="four contiguous sound tables; trailing 16 bytes explicit padding")

    # 7B99F0 / 7B99F4.
    b.add_symbol("o725D10", "D_803A8340_7B99F0", "s16", [], offset=0x0)
    b.add_symbol("o725D10", "gHudTimerAscii", "u8", [12], offset=0x4,
                 note="writable 12-byte buffer, capacity > max '%%d:%%02d' + NUL")
    b.add_chunk(
        "sssvnx_independent_725D10.c", "ind_725D10", "o725D10", 0x0, 0x10,
        "independent", ["D_803A8340_7B99F0", "gHudTimerAscii"])

    # 2CB20 (D_80151424 actual link name; D_803A5590 is source-scan only).
    b.add_symbol("2CB20", "D_80151424", "u16", [], offset=0x4,
                 note="u16 word at 0x2CB24 read by particle renderer == 1 check")
    b.add_chunk(
        "sssvnx_independent_2CB20.c", "ind_2CB20", "2CB20", 0x0, 0x10,
        "independent", ["D_80151424"],
        notes="0x2CB20 word 2 retained as 4-byte padding; u16 D_80151424=0; 10-byte tail")

    # Particle group: independent overlapping views of [0x7B3770,0x7B4430).
    b.add_symbol("o6DCA10", "D_803A1BB0_7B3260", "struct098", [160],
                 offset=0x0, note="struct098[160] stride 8; only first 16 nonzero")
    b.add_symbol("o6DCA10", "D_803A20B0_7B3760", "u16", [8], offset=0x500)
    b.add_symbol("o6DCA10", "D_803A20C0_7B3770", "struct099", [136],
                 offset=0x510,
                 note="struct099[136] stride 24; 120 base + 16 overlapped strides; "
                      "ID 124 reaches element 124 (offset 0x7B4310)")
    b.add_symbol("o6DCA10", "D_803A2C00_7B42B0", "s16", [64, 3],
                 offset=0x1050,
                 note="independent s16[64][3] view of bytes 0x7B42B0..0x7B4430")
    # D_803A231C_7B39CC is record 25 field unk4 inside D_803A20C0, not an
    # independent object. overlay2_6DCA10.c is staged to read the typed field
    # directly (no generated symbol).
    b.add_chunk(
        "sssvnx_particle_data.c", "particles_ibbs", "o6DCA10", 0x0, 0x500,
        "particles", ["D_803A1BB0_7B3260"],
        notes="struct098[160] exact label extent 0x500")
    b.add_chunk(
        "sssvnx_particle_data.c", "particles_colors", "o6DCA10", 0x500, 0x510,
        "particles", ["D_803A20B0_7B3760"])
    b.add_chunk(
        "sssvnx_particle_data.c", "particles_table", "o6DCA10", 0x510, 0x11D0,
        "particles", ["D_803A20C0_7B3770"],
        notes="src bytes 0x510..0x11D0 = 136 struct099 records")
    b.add_chunk(
        "sssvnx_particle_data.c", "particles_vector", "o6DCA10", 0x1050,
        0x11D0, "particles", ["D_803A2C00_7B42B0"],
        overlap=["D_803A20C0_7B3770"],
        notes="independent read-only view of the same 384 bytes; no mutation")
    b.add_chunk(
        "sssvnx_particle_data.c", "particles_tail", "o6DCA10", 0x11D0, 0x11E0,
        "particles", [],
        notes="16-byte tail matching disabled unkfoo[] words")
    b.overlaps.append({
        "region": "o6DCA10",
        "bytes": [0x1050, 0x11D0],
        "views": ["D_803A20C0_7B3770", "D_803A2C00_7B42B0"],
        "reason": "source code only reads both views; pointer identity is never "
                  "observed, so independently decoded typed views preserve "
                  "values without introducing an overread",
    })

    # Validate D_803A231C source relation: its label bytes are element 25 unk4.
    raw = b.raw("o6DCA10")
    alias_val = struct.unpack_from(">h", raw, 0x76C)[0]
    rec_val = struct.unpack_from(">h", raw, 0x510 + 25 * 24 + 4)[0]
    if alias_val != rec_val:
        _fail("D_803A231C label value disagrees with D_803A20C0[25].unk4")
    # Validate references to disabled initializer controls where present.
    if struct.unpack_from(">h", raw, 0x510 + 124 * 24)[0] != 0x0200:
        _fail("particle record 124 initial unk0 drifted")
    return b


def _float_literal(bits):
    value = struct.unpack(">f", bits.to_bytes(4, "big"))[0]
    if not math.isfinite(value):
        _fail("non-finite float in data cannot be emitted exactly")
    return value.hex() + "f"


def _hex_list(data, per_line=16):
    lines = []
    for start in range(0, len(data), per_line):
        chunk = data[start:start + per_line]
        lines.append("    " + ", ".join(f"0x{b:02X}" for b in chunk) + ",")
    return "\n".join(lines)


def _decode_values(kind, raw, offset, dims):
    count = 1
    for d in dims:
        count *= d
    data = raw[offset:offset + count * ELEM_SIZES[kind]]
    if kind == "u8":
        vals = [f"0x{b:02X}U" for b in data]
    elif kind == "s16":
        nums = struct.unpack(">" + "h" * count, data)
        vals = [str(v) for v in nums]
    elif kind == "u16":
        nums = struct.unpack(">" + "H" * count, data)
        vals = [f"0x{v:04X}U" for v in nums]
    elif kind == "s32":
        nums = struct.unpack(">" + "i" * count, data)
        vals = [str(v) for v in nums]
    elif kind == "f32":
        nums = struct.unpack(">" + "I" * count, data)
        vals = [_float_literal(v) for v in nums]
    elif kind == "struct077":
        rows = []
        for i in range(count):
            a, b_, c = struct.unpack_from(">3h", data, i * 6)
            rows.append(f"{{ {a}, {b_}, {c} }}")
        return rows
    elif kind == "struct098":
        rows = []
        for i in range(count):
            fbits = struct.unpack_from(">I", data, i * 8)[0]
            pid = struct.unpack_from(">h", data, i * 8 + 4)[0]
            pad = data[i * 8 + 6:i * 8 + 8]
            if pad != b"\x00\x00":
                _fail(f"struct098 row {i} has nonzero padding {pad.hex()}")
            rows.append(f"{{ {_float_literal(fbits)}, {pid} }}")
        return rows
    elif kind == "struct099":
        rows = []
        for i in range(count):
            r = data[i * 24:(i + 1) * 24]
            unk0 = struct.unpack_from(">H", r, 0)[0]
            unk2 = r[2]
            pad3 = r[3]
            unk4 = struct.unpack_from(">h", r, 4)[0]
            unk6 = r[6]
            pad7 = ", ".join(f"0x{x:02X}U" for x in r[7:11])
            unkB, unkC, unkD = r[11], r[12], r[13]
            unkE = struct.unpack_from(">H", r, 14)[0]
            unk10 = struct.unpack_from(">H", r, 16)[0]
            unk12 = ", ".join(f"0x{x:02X}U" for x in r[18:24])
            rows.append(
                f"{{ 0x{unk0:04X}U, 0x{unk2:02X}U, 0x{pad3:02X}U, {unk4}, "
                f"0x{unk6:02X}U, {{ {pad7} }}, 0x{unkB:02X}U, "
                f"0x{unkC:02X}U, 0x{unkD:02X}U, 0x{unkE:04X}U, "
                f"0x{unk10:04X}U, {{ {unk12} }} }}")
        return rows
    else:
        _fail(f"unknown kind {kind}")
    return vals


def _shape_initializer(kind, raw, offset, dims):
    values = _decode_values(kind, raw, offset, dims)
    if not dims:
        if kind in ("struct077", "struct098", "struct099"):
            return values[0]
        return values[0]
    if kind.startswith("struct") or len(dims) == 1:
        if kind.startswith("struct"):
            lines = ["{"]
            for row in values:
                lines.append("    " + row + ",")
            lines.append("}")
            return "\n".join(lines)
        lines = ["{"]
        for i in range(0, len(values), 12):
            lines.append("    " + ", ".join(values[i:i + 12]) + ",")
        lines.append("}")
        return "\n".join(lines)
    if len(dims) == 2:
        rows, cols = dims
        lines = ["{"]
        for r in range(rows):
            row = values[r * cols:(r + 1) * cols]
            lines.append("    { " + ", ".join(row) + " },")
        lines.append("}")
        return "\n".join(lines)
    _fail(f"unsupported dims {dims}")


def emit_chunk(lines, chunk, region_raw, manifest):
    chunk_id = chunk["id"]
    start, end = chunk["start"], chunk["end"]
    raw = region_raw
    section = f".data.sssvnx_{chunk_id}"
    section_macro = f"SSSVNX_OVERLAY2_SECTION_{chunk_id.upper().replace('-', '_')}"
    lines.append(f"/* chunk {chunk_id}: source [0x{start:X},0x{end:X}) "
                 f"({end - start} bytes) */")
    lines.append(f'#define {section_macro} "{section}"')
    lines.append("")
    cursor = 0
    for spec in chunk["symbols"]:
        rel = spec["source_offset"] - start
        if rel < cursor:
            _fail(f"{chunk_id}: symbol {spec['name']} overlaps emitted layout")
        if rel > cursor:
            pad = raw[start + cursor:start + rel]
            name = f"sssvnx_pad_{chunk_id}_{cursor:04X}_{rel - cursor:04X}"
            lines.append(f"SSSVNX_OVERLAY2_DATA({section_macro}, 1)")
            lines.append(f"u8 {name}[{len(pad)}] = {{")
            lines.append(_hex_list(pad))
            lines.append("};")
            lines.append("")
            manifest["pads"].append({
                "name": name, "chunk": chunk_id, "size": len(pad),
                "source_offset": start + cursor, "sha256": _sha256(pad),
            })
        cursor = rel
        lines.append(f"SSSVNX_OVERLAY2_DATA({section_macro}, {spec['alignment']})")
        ctype = CTYPES[spec["kind"]]
        dims = "".join(f"[{d}]" for d in spec["dims"])
        init = _shape_initializer(
            spec["kind"], raw, spec["source_offset"], spec["dims"])
        lines.append(f"{ctype} {spec['name']}{dims} = {init};")
        lines.append("")
        manifest["symbols"][spec["name"]] = {
            "file": chunk["out_file"], "chunk": chunk_id,
            "region": spec["region"], "kind": spec["kind"],
            "dims": spec["dims"], "size": spec["size"],
            "alignment": spec["alignment"],
            "source_offset": spec["source_offset"],
            "emitted_offset": spec["source_offset"] - start,
            "note": spec["note"],
        }
        cursor = rel + spec["size"]
    total = end - start
    if cursor < total:
        pad = raw[start + cursor:start + total]
        name = f"sssvnx_pad_{chunk_id}_{cursor:04X}_{total - cursor:04X}"
        lines.append(f"SSSVNX_OVERLAY2_DATA({section_macro}, 1)")
        lines.append(f"u8 {name}[{len(pad)}] = {{")
        lines.append(_hex_list(pad))
        lines.append("};")
        lines.append("")
        manifest["pads"].append({
            "name": name, "chunk": chunk_id, "size": len(pad),
            "source_offset": start + cursor, "sha256": _sha256(pad),
        })
    if cursor > total:
        _fail(f"{chunk_id}: emitted layout exceeds chunk")
    if cursor != total and not chunk["symbols"]:
        pass
    lines.append("")


def emit_file(out_file, chunks, builder, manifest):
    lines = [
        "/* Generated by gen_overlay2_data.py. Do not edit. */",
        "/* Determine from pinned asm/YAML/ld/ROM and rom_assets.json. */",
        "#include <stdint.h>",
        "#include <ultra64.h>",
        '#include "common.h"',
        "",
        "#if defined(__GNUC__)",
        "#define SSSVNX_OVERLAY2_DATA(section_name, align) \\",
        "    __attribute__((used, section(section_name), aligned(align)))",
        "#else",
        "#define SSSVNX_OVERLAY2_DATA(section_name, align)",
        "#endif",
        "",
        "_Static_assert(sizeof(u8) == 1 && sizeof(s16) == 2 && sizeof(u16) == 2 && sizeof(s32) == 4 && sizeof(f32) == 4, \"scalar sizes\");",
        "_Static_assert(sizeof(struct077) == 6, \"struct077 size\");",
        "_Static_assert(__builtin_offsetof(struct077, unk0) == 0 && __builtin_offsetof(struct077, unk2) == 2 && __builtin_offsetof(struct077, unk4) == 4 && _Alignof(struct077) == 2, \"struct077 fields\");",
        "_Static_assert(sizeof(struct098) == 8, \"struct098 size\");",
        "_Static_assert(__builtin_offsetof(struct098, unk0) == 0 && __builtin_offsetof(struct098, id) == 4 && _Alignof(struct098) == 4, \"struct098 fields\");",
        "_Static_assert(sizeof(struct099) == 24 && _Alignof(struct099) == 2, \"struct099 size\");",
        "_Static_assert(__builtin_offsetof(struct099, unk0) == 0 && __builtin_offsetof(struct099, unk2) == 2 && __builtin_offsetof(struct099, pad3) == 3, \"struct099 fields 0\");",
        "_Static_assert(__builtin_offsetof(struct099, unk4) == 4 && __builtin_offsetof(struct099, unk6) == 6 && __builtin_offsetof(struct099, pad7) == 7, \"struct099 fields 1\");",
        "_Static_assert(__builtin_offsetof(struct099, unkB) == 11 && __builtin_offsetof(struct099, unkC) == 12 && __builtin_offsetof(struct099, unkD) == 13, \"struct099 fields 2\");",
        "_Static_assert(__builtin_offsetof(struct099, unkE) == 14 && __builtin_offsetof(struct099, unk10) == 16 && __builtin_offsetof(struct099, unk12) == 18, \"struct099 fields 3\");",
        "_Static_assert(sizeof(((struct099 *)0)->unk0) == 2 && sizeof(((struct099 *)0)->unk2) == 1 && sizeof(((struct099 *)0)->unk4) == 2 && sizeof(((struct099 *)0)->unk6) == 1 && sizeof(((struct099 *)0)->unkE) == 2 && sizeof(((struct099 *)0)->unk10) == 2, \"struct099 widths\");",
        "_Static_assert(sizeof(((struct098 *)0)->unk0) == 4 && sizeof(((struct098 *)0)->id) == 2, \"struct098 widths\");",
        "",
    ]
    for chunk in chunks:
        emit_chunk(lines, chunk, builder.raw(chunk["region"]), manifest)
    # Aliases belonging to this file must be in the same translation unit as
    # their target C definition for GAS .set to resolve section-relative.
    for alias in builder.aliases:
        if alias["out_file"] != out_file:
            continue
        lines.extend([
            f"/* Verified alias {alias['name']} -> {alias['target']}"
            f" + 0x{alias['delta']:X}: {alias['note']} */",
            "__asm__(",
            f'    ".globl {alias["name"]}\\n"',
            f'    ".type {alias["name"]}, %object\\n"',
            f'    ".size {alias["name"]}, {alias["size"]}\\n"',
            f'    ".set {alias["name"]}, {alias["target"]} + 0x{alias["delta"]:X}\\n"',
            ");",
            "",
        ])
        manifest["aliases"][alias["name"]] = {
            "file": out_file, "region": alias["region"],
            "target": alias["target"], "delta": alias["delta"],
            "kind": alias["kind"], "size": alias["size"],
            "source_offset": alias["source_offset"], "note": alias["note"],
        }
    return "\n".join(lines).rstrip() + "\n"


def generate(sssv_root, rom_path, table_path, out_dir, manifest_path,
             groups=None):
    selected = list(("gorilla", "pose", "independent", "particles"))
    if groups is not None:
        selected = list(groups)
        for g in selected:
            if g not in OUTPUT_FILES:
                _fail(f"unknown group {g}")
    rom, table = load_rom(rom_path, table_path)
    regions = parse_regions(sssv_root, rom, table)
    builder = build_model(regions)
    symbols, chunks, aliases = builder.symbols, builder.chunks, builder.aliases

    # Every emitted symbol must belong to a selected batch or be a deliberately
    # generated helper; unselected batches emit empty files so ON can be linked
    # incrementally while the final build emits every group.
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    manifest = {
        "generator": "gen_overlay2_data.py",
        "groups": selected,
        "regions": {
            key: {
                "asm": REGION_DEFS[key]["asm"],
                "rom_start": REGION_DEFS[key]["rom"],
                "rom_end": REGION_DEFS[key]["rom"] + REGION_DEFS[key]["size"],
                "vram_start": REGION_DEFS[key]["vram"],
                "size": REGION_DEFS[key]["size"],
                "sha256": regions[key]["sha256"],
                "label_count": len(regions[key]["labels"]),
                "directive_count": len(regions[key]["directives"]),
            }
            for key in REGION_DEFS
        },
        "files": {},
        "symbols": {},
        "aliases": {},
        "pads": [],
        "overlaps": builder.overlaps,
        "counts": {},
    }
    by_file = {}
    for chunk in chunks:
        by_file.setdefault(chunk["out_file"], []).append(chunk)
    for group in ("gorilla", "pose", "independent", "particles"):
        for name in OUTPUT_FILES[group]:
            path = out / name
            if group not in selected:
                text = ("/* Generated by gen_overlay2_data.py. Do not edit. */\n"
                        f"/* Batch {group} not selected in this build. */\n")
            else:
                text = emit_file(name, by_file.get(name, []), builder, manifest)
            path.write_text(text, encoding="utf-8", newline="\n")
            manifest["files"][name] = {
                "group": group,
                "size": len(text.encode("utf-8")),
                "sha256": _sha256(text.encode("utf-8")),
                "selected": group in selected,
            }
    manifest["counts"] = {
        "symbols_by_group": {
            g: sum(1 for c in chunks if c["group"] == g
                   for _ in c["symbols"])
            for g in ("gorilla", "pose", "independent", "particles")
        },
        "aliases": len(aliases),
        "total_symbols": len(symbols) + len(aliases),
    }
    manifest["selected_symbols"] = sorted(
        [s for c in chunks if c["group"] in selected for s in
         [d["name"] for d in c["symbols"]]] +
        [a["name"] for a in aliases
         if a["out_file"] in manifest["files"] and
         manifest["files"][a["out_file"]]["selected"]])
    manifest_path = Path(manifest_path)
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(
        json.dumps(manifest, indent=2, sort_keys=True) + "\n",
        encoding="utf-8", newline="\n")
    summary = " ".join(
        f"{g}={manifest['counts']['symbols_by_group'][g]}"
        for g in ("gorilla", "pose", "independent", "particles"))
    print(f"SSSV_NATIVE_OVERLAY2_DATA groups={','.join(selected)} {summary} "
          f"aliases={len(aliases)} files={len(manifest['files'])}")
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", required=True)
    parser.add_argument("--rom", required=True)
    parser.add_argument("--table", required=True)
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--manifest", required=True)
    parser.add_argument("--groups", default="all",
                        help="comma-separated batch list (default all)")
    args = parser.parse_args(argv)
    groups = None
    group_spec = args.groups.strip()
    if group_spec not in ("", "all"):
        groups = [g.strip() for g in group_spec.split(",")]
        if not all(groups):
            print("gen_overlay2_data: empty group entry", file=sys.stderr)
            return 1
    try:
        return generate(args.sssv, args.rom, args.table, args.out_dir,
                        args.manifest, groups)
    except Exception as exc:
        print(f"gen_overlay2_data: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
