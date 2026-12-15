#!/usr/bin/env python3
"""Generate typed Dan clip definitions and ON-only RAM bank aliases.

The pinned mkst/sssv Dan data segments are raw N64 big-endian blobs whose
animation descriptors contain 32-bit N64 VRAM pointers. Native playback must
read typed host values through stable pointers, so this generator:

* joins ``dan.h``'s clip/ExtraRomData tables, the pinned ROM-qualified rig
  symbols, and the current build's ``rom_assets.json`` segment metadata;
* validates every pointer relative to its own segment with checked bounds,
  alignment, null/count, rig-header overlap and sharing rules;
* verifies both existing C-data controls (clips 0 and 1) keyframe-for-keyframe;
* emits native scalar ``RigAnimation`` objects plus owned static keyframe
  arrays for the 31 raw clips; and
* emits one assembly unit with the two shared BSS DMA scratch banks and all 66
  section-relative RAM aliases (never absolute N64 RAM addresses).

Nothing is written outside ``--out-c``/``--out-s`` and no ROM-derived content
is embedded in this tool; it reads the verified local ROM at build time.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import struct
import sys
from pathlib import Path

CLIP_COUNT = 33
TRACK_COUNT = 10
RIG_HEADER_BYTES = 0x54
DESCRIPTOR_OFFSET = 4
DESCRIPTOR_SIZE = 8
KEYFRAME_SIZE = 14
TRACK_FIELD_OFFSETS = (0, 2, 4, 6, 8, 10, 12)


class DanLayoutError(ValueError):
    def __init__(self, clip, offset, message):
        self.clip = int(clip)
        self.offset = int(offset)
        super().__init__(f"clip={self.clip} offset=0x{self.offset:X}: {message}")


def _s16(value):
    value &= 0xFFFF
    return value - 0x10000 if value & 0x8000 else value


def _parse_c_int(token):
    text = token.strip()
    sign = 1
    if text.startswith("-"):
        sign = -1
        text = text[1:]
    elif text.startswith("+"):
        text = text[1:]
    text = text.rstrip("uUlL")
    if not re.fullmatch(r"0[xX][0-9A-Fa-f]+|\d+", text):
        raise ValueError("not an integer literal: " + token)
    return sign * int(text, 0)


def parse_n64_animation(segment, segment_vram, rig_offset, clip_index):
    """Decode the N64 in-segment RigAnimation layout with checked pointers."""
    data = bytes(segment)
    length = len(data)
    if rig_offset < 0 or rig_offset + RIG_HEADER_BYTES > length:
        raise DanLayoutError(clip_index, max(rig_offset, 0),
                             "truncated rig header")
    header_pad = data[rig_offset + 2:rig_offset + 4]
    if header_pad != b"\x00\x00":
        raise DanLayoutError(clip_index, rig_offset + 2,
                             "nonzero rig header padding")
    leading = struct.unpack_from(">h", data, rig_offset)[0]
    tracks = []
    ranges = []
    used_end = rig_offset + RIG_HEADER_BYTES
    for track_index in range(TRACK_COUNT):
        desc = rig_offset + DESCRIPTOR_OFFSET + track_index * DESCRIPTOR_SIZE
        pointer, count, pad = struct.unpack_from(">IhH", data, desc)
        if pad != 0:
            raise DanLayoutError(clip_index, desc + 6,
                                 "nonzero track descriptor padding")
        if count < 0:
            raise DanLayoutError(clip_index, desc + 4,
                                 "negative track keyframe count")
        if pointer == 0:
            if count != 0:
                raise DanLayoutError(clip_index, desc,
                                     "null keyframe pointer with nonzero count")
            tracks.append({"pointer": 0, "offset": None, "count": 0,
                           "keyframes": None})
            continue
        if count == 0:
            raise DanLayoutError(clip_index, desc,
                                 "non-null keyframe pointer with zero count")
        if pointer & 1:
            raise DanLayoutError(clip_index, desc,
                                 "misaligned keyframe pointer")
        if pointer < segment_vram:
            raise DanLayoutError(clip_index, desc,
                                 "keyframe pointer below its own segment")
        offset = pointer - segment_vram
        if offset >= length:
            raise DanLayoutError(clip_index, desc,
                                 "keyframe pointer outside its own segment")
        if offset & 1:
            raise DanLayoutError(clip_index, desc,
                                 "misaligned keyframe offset")
        end = offset + count * KEYFRAME_SIZE
        if end > length:
            raise DanLayoutError(clip_index, offset,
                                 "keyframe range exceeds its segment")
        if offset < rig_offset + RIG_HEADER_BYTES and rig_offset < end:
            raise DanLayoutError(clip_index, offset,
                                 "keyframe range overlaps the rig header")
        keyframes = []
        for k in range(count):
            keyframes.append(list(struct.unpack_from(
                ">6hH", data, offset + k * KEYFRAME_SIZE)))
        tracks.append({"pointer": pointer, "offset": offset, "count": count,
                       "keyframes": keyframes})
        ranges.append((offset, end, count))
        if end > used_end:
            used_end = end
    for i in range(len(ranges)):
        for j in range(i + 1, len(ranges)):
            a_start, a_end, a_count = ranges[i]
            b_start, b_end, b_count = ranges[j]
            if max(a_start, b_start) < min(a_end, b_end):
                if a_start == b_start and a_count == b_count:
                    continue
                raise DanLayoutError(
                    clip_index, max(a_start, b_start),
                    "partially overlapping keyframe ranges")
    return {"leading": leading, "tracks": tracks, "used_end": used_end}


def parse_control_c(path):
    """Parse one of the two pinned C data controls (7D1AD0.c / 7D2F50.c)."""
    text = Path(path).read_text(encoding="utf-8", errors="replace")
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    token_re = re.compile(r"-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*")
    arrays = {}
    for match in re.finditer(
            r"RigKeyframe\s+([A-Za-z_]\w*)\s*\[\s*\]\s*=\s*\{(.*?)\}\s*;",
            text, re.S):
        name = match.group(1)
        values = [_parse_c_int(tok) for tok in token_re.findall(match.group(2))]
        if len(values) == 0 or len(values) % 7 != 0:
            raise ValueError(f"{name}: keyframe values are not a multiple of 7")
        keyframes = []
        for offset in range(0, len(values), 7):
            row = values[offset:offset + 7]
            signed = [_s16(v) for v in row[:6]]
            duration = row[6] & 0xFFFF
            keyframes.append(signed + [duration])
        if name in arrays:
            raise ValueError("duplicate keyframe array: " + name)
        arrays[name] = keyframes
    animations = list(re.finditer(
        r"RigAnimation\s+([A-Za-z_]\w*)\s*=\s*\{(.*?)\}\s*;",
        text, re.S))
    if len(animations) != 1:
        raise ValueError(f"expected exactly one RigAnimation definition, found {len(animations)}")
    anim = animations[0]
    symbol = anim.group(1)
    body = anim.group(2)
    tokens = re.findall(r"[A-Za-z_]\w*|-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*", body)
    if len(tokens) != 1 + 2 * TRACK_COUNT:
        raise ValueError(f"{symbol}: expected leading field plus {TRACK_COUNT} track pairs")
    leading = _s16(_parse_c_int(tokens[0]))
    tracks = []
    for track_index in range(TRACK_COUNT):
        pointer_token = tokens[1 + 2 * track_index]
        count_token = tokens[2 + 2 * track_index]
        count = _parse_c_int(count_token)
        if count < 0:
            raise ValueError(f"{symbol}: negative track count")
        if pointer_token in ("NULL", "0"):
            if count != 0:
                raise ValueError(f"{symbol}: null track has nonzero count")
            tracks.append({"pointer": "NULL", "offset": None, "count": 0,
                           "keyframes": None})
            continue
        if pointer_token not in arrays:
            raise ValueError(f"{symbol}: unknown keyframe array {pointer_token}")
        keyframes = arrays[pointer_token]
        if len(keyframes) != count:
            raise ValueError(
                f"{symbol}: count {count} disagrees with {pointer_token} length {len(keyframes)}")
        tracks.append({"pointer": pointer_token, "offset": None,
                       "count": count, "keyframes": keyframes})
    return {"leading": leading, "tracks": tracks, "symbol": symbol}


def parse_dan_header(path):
    """Parse the pinned dan.h clip tables without modifying selection logic."""
    text = Path(path).read_text(encoding="utf-8", errors="replace")
    if "ExtraRomData D_803B6890_7C7F40[33] = {" not in text:
        raise ValueError("dan.h ExtraRomData table missing")
    extra_block = text.split("ExtraRomData D_803B6890_7C7F40[33] = {", 1)[1].split("};", 1)[0]
    extra_matches = re.findall(
        r"\{\s*(__7D\w+SegmentRomStart)\s*,\s*(__7D\w+SegmentRomEnd)\s*,\s*"
        r"(__7D\w+SegmentStart)\s*,\s*(__7D\w+SegmentDataEnd)\s*,\s*"
        r"(__7D\w+SegmentStart)\s*,?\s*\}", extra_block)
    if len(extra_matches) != CLIP_COUNT:
        raise ValueError(f"dan.h ExtraRomData entry count {len(extra_matches)} != {CLIP_COUNT}")
    extras = []
    for rom_start_sym, rom_end_sym, ram_start_sym, ram_end_sym, ram_dest_sym in extra_matches:
        match = re.fullmatch(r"__([0-9A-F]{6})SegmentStart", ram_start_sym)
        if not match:
            raise ValueError("unexpected RAM start symbol: " + ram_start_sym)
        base = match.group(1)
        if (rom_start_sym != f"__{base}SegmentRomStart" or
                rom_end_sym != f"__{base}SegmentRomEnd" or
                ram_end_sym != f"__{base}SegmentDataEnd" or
                ram_dest_sym != ram_start_sym):
            raise ValueError(f"inconsistent dan.h row for {base}")
        extras.append({
            "base": base,
            "rom_start_symbol": rom_start_sym,
            "rom_end_symbol": rom_end_sym,
            "ram_start_symbol": ram_start_sym,
            "ram_end_symbol": ram_end_sym,
            "ram_dest_symbol": ram_dest_sym,
            "ram_dest_equals_start": ram_dest_sym == ram_start_sym,
        })
    if "ClipData D_803B7000_7C86B0[33] = {" not in text:
        raise ValueError("dan.h ClipData table missing")
    clip_block = text.split("ClipData D_803B7000_7C86B0[33] = {", 1)[1].split("};", 1)[0]
    clip_matches = re.findall(
        r"\{\s*([A-Za-z_]\w*)\s*,\s*(NULL|[A-Za-z_]\w*)\s*,?\s*\}", clip_block)
    if len(clip_matches) != CLIP_COUNT:
        raise ValueError(f"dan.h ClipData entry count {len(clip_matches)} != {CLIP_COUNT}")
    clips = []
    for anim, sfx in clip_matches:
        if not anim.startswith("D_"):
            raise ValueError("unexpected clip anim symbol: " + anim)
        clips.append({"anim": anim, "sfx": None if sfx == "NULL" else sfx})
    slots = [0, 23, 10]
    slot_match = re.search(
        r"s16\s+D_803B6B24_7C81D4\s*\[\s*3\s*\]\s*=\s*\{(.*?)\}\s*;", text, re.S)
    if slot_match is None:
        raise ValueError("D_803B6B24_7C81D4 slot offset table missing from dan.h")
    tokens = re.findall(r"-?(?:0x[0-9A-Fa-f]+|\d+)", slot_match.group(1))
    if [_parse_c_int(t) for t in tokens] != slots:
        raise ValueError("D_803B6B24_7C81D4 slot offsets drifted")
    return {"extra": extras, "clips": clips, "slots": slots}


def parse_rig_symbols(path):
    symbols = {}
    for line in Path(path).read_text(encoding="utf-8", errors="replace").splitlines():
        match = re.match(
            r"^\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+)\s*;\s*//\s*rom:\s*(0x[0-9A-Fa-f]+)",
            line)
        if not match:
            continue
        name = match.group(1)
        if not name.startswith("D_803F") or not re.search(r"_7D[0-9A-Fa-f]+$", name):
            continue
        vram = int(match.group(2), 16)
        rom = int(match.group(3), 16)
        name_match = re.fullmatch(r"D_([0-9A-F]{8})_([0-9A-F]{6})", name)
        if name_match is None:
            raise ValueError(f"malformed ROM-qualified rig symbol: {name}")
        if int(name_match.group(1), 16) != vram:
            raise ValueError(f"rig symbol VRAM mismatch: {name} vram=0x{vram:X}")
        if int(name_match.group(2), 16) != rom:
            raise ValueError(f"rig symbol ROM mismatch: {name} rom=0x{rom:X}")
        symbols[name] = {"vram": vram, "rom": rom}
    return symbols


def build_clips(sssv_root, rom_path, table_path):
    """Join pinned sources with the current build's ROM metadata."""
    sssv = Path(sssv_root)
    table = json.loads(Path(table_path).read_text(encoding="utf-8"))
    rom_bytes = Path(rom_path).read_bytes()
    rom_meta = table.get("rom")
    if not isinstance(rom_meta, dict) or "sha256" not in rom_meta:
        raise ValueError("rom_assets.json is missing verified ROM metadata")
    digest = hashlib.sha256(rom_bytes).hexdigest().upper()
    if digest != str(rom_meta["sha256"]).upper():
        raise ValueError("ROM SHA-256 disagrees with rom_assets.json")
    if "size" in rom_meta and len(rom_bytes) != int(rom_meta["size"]):
        raise ValueError("ROM size disagrees with rom_assets.json")
    segments = {s["symbol"]: s for s in table.get("segments", [])}
    header = parse_dan_header(sssv / "src.us" / "sssv" / "dan.h")
    rigs = parse_rig_symbols(sssv / "symbol_addrs.us.txt")
    controls = {
        0: sssv / "src.us" / "data" / "7D1AD0.c",
        1: sssv / "src.us" / "data" / "7D2F50.c",
    }
    clips = []
    for index in range(CLIP_COUNT):
        extra = header["extra"][index]
        clip_table = header["clips"][index]
        base = extra["base"]
        segment_symbol = "_" + base
        seg = segments.get(segment_symbol)
        if seg is None:
            raise ValueError(f"clip {index}: missing segment {segment_symbol} in rom_assets.json")
        if seg["start"] != int(base, 16):
            raise ValueError(f"clip {index}: segment start mismatch for {segment_symbol}")
        vram = seg.get("vram")
        if not isinstance(vram, int):
            raise ValueError(f"clip {index}: segment has no VRAM base")
        rig_symbol = clip_table["anim"]
        rig = rigs.get(rig_symbol)
        if rig is None:
            raise ValueError(f"clip {index}: missing published rig symbol {rig_symbol}")
        rig_vram = rig["vram"]
        rig_rom = rig["rom"]
        if not (seg["start"] <= rig_rom < seg["end"]):
            raise DanLayoutError(index, rig_rom - seg["start"],
                                 "rig ROM address outside its segment")
        rig_offset = rig_rom - seg["start"]
        if rig_offset != rig_vram - vram:
            raise DanLayoutError(index, rig_offset,
                                 "rig ROM/VRAM offsets disagree")
        segment = rom_bytes[seg["start"]:seg["end"]]
        parsed = parse_n64_animation(segment, vram, rig_offset, index)
        used_end = parsed["used_end"]
        if used_end > len(segment):
            raise DanLayoutError(index, used_end, "used end outside segment")
        trailing = segment[used_end:]
        if any(trailing):
            first = used_end + next(i for i, b in enumerate(trailing) if b)
            raise DanLayoutError(index, first, "nonzero trailing padding byte")
        data_end = (used_end + 15) & ~15
        if data_end != len(segment):
            raise DanLayoutError(
                index, used_end,
                f"logical data end 0x{data_end:X} != segment size 0x{len(segment):X}")
        count_sum = sum(track["count"] for track in parsed["tracks"])
        if parsed["leading"] != count_sum:
            raise DanLayoutError(
                index, rig_offset,
                f"leading field {parsed['leading']} != keyframe count sum {count_sum}")
        source_kind = "raw"
        if index in controls:
            source_kind = "c_control"
            control = parse_control_c(controls[index])
            if control["leading"] != parsed["leading"]:
                raise DanLayoutError(index, rig_offset,
                                     "C control leading field mismatch")
            if len(control["tracks"]) != TRACK_COUNT:
                raise DanLayoutError(index, rig_offset,
                                     "C control track count mismatch")
            for track_index, (got, want) in enumerate(
                    zip(parsed["tracks"], control["tracks"])):
                if got["count"] != want["count"] or got["keyframes"] != want["keyframes"]:
                    raise DanLayoutError(index, rig_offset,
                                         f"C control track {track_index} mismatch")
            if control.get("symbol") and control["symbol"] != rig_symbol:
                raise DanLayoutError(index, rig_offset,
                                     "C control symbol identity mismatch")
        clips.append({
            "index": index,
            "segment_symbol": segment_symbol,
            "rom_start": seg["start"],
            "rom_end": seg["end"],
            "segment_size": seg["end"] - seg["start"],
            "vram": vram,
            "rig_symbol": rig_symbol,
            "rig_rom": rig_rom,
            "rig_vram": rig_vram,
            "rig_offset": rig_offset,
            "bank": None,
            "bank_vram": vram,
            "source_kind": source_kind,
            "leading": parsed["leading"],
            "tracks": parsed["tracks"],
            "used_end": used_end,
            "data_end": data_end,
        })
    groups = {}
    for clip in clips:
        groups.setdefault(clip["vram"], []).append(clip)
    banks = []
    for bank_index, vram in enumerate(sorted(groups)):
        group = groups[vram]
        capacity = max(clip["data_end"] for clip in group)
        banks.append({
            "index": bank_index,
            "vram": vram,
            "capacity": capacity,
            "clips": [clip["index"] for clip in group],
        })
        for clip in group:
            clip["bank"] = bank_index
    if len(banks) != 2:
        raise ValueError(f"expected two Dan DMA banks, found {len(banks)}")
    return {"clips": clips, "banks": banks}


def emit_dan_c(model):
    """Emit typed native RigAnimation definitions for the raw clips only."""
    lines = [
        "/* Generated by gen_dan_data.py. Do not edit. */",
        "/* Native typed RigAnimation/keyframe definitions for raw Dan clips. */",
        "/* The two C-data controls are compiled from their existing data files. */",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "#include <ultra64.h>",
        '#include "common.h"',
        "",
        '_Static_assert(sizeof(RigKeyframe) == 14, "RigKeyframe size");',
        '_Static_assert(sizeof(BoneTrack) == 16, "BoneTrack size");',
        '_Static_assert(offsetof(RigAnimation, boneTrack) == 8, "RigAnimation boneTrack offset");',
        "",
    ]
    for clip in model["clips"]:
        if clip.get("source_kind") != "raw":
            continue
        index = clip["index"]
        clip_arrays = []
        range_names = {}
        for track_index, track in enumerate(clip["tracks"]):
            count = track["count"]
            if count == 0:
                continue
            key = (track["offset"], count)
            if key in range_names:
                continue
            name = f"sssvnx_dan_c{index:02d}_t{track_index:02d}"
            range_names[key] = name
            clip_arrays.append((name, track["keyframes"]))
        for name, keyframes in clip_arrays:
            lines.append(f"static RigKeyframe {name}[] = {{")
            flat = []
            for keyframe in keyframes:
                flat.extend(str(int(value)) for value in keyframe)
            for offset in range(0, len(flat), 14):
                chunk = flat[offset:offset + 14]
                lines.append("    " + ", ".join(chunk) + ",")
            lines.append("};")
            lines.append("")
        lines.append(f"RigAnimation {clip['rig_symbol']} = {{")
        lines.append(f"    {int(clip['leading'])},")
        for track_index, track in enumerate(clip["tracks"]):
            count = track["count"]
            if count == 0:
                lines.append("    0, 0,")
            else:
                name = range_names[(track["offset"], count)]
                lines.append(f"    {name}, {int(count)},")
        lines.append("};")
        lines.append("")
    return "\n".join(lines)


def emit_dan_ram_s(model):
    """Emit two guarded BSS bank anchors and 66 section-relative aliases."""
    lines = [
        "/* Generated by gen_dan_data.py. Do not edit. */",
        "/* ON-only raw DMA scratch banks and section-relative RAM aliases. */",
        "    .section .bss.sssvnx_dan_banks,\"aw\",%nobits",
    ]
    for bank in model["banks"]:
        bank_index = int(bank["index"])
        capacity = int(bank["capacity"])
        lines.extend([
            "    .balign 16",
            f"    .globl sssvnx_dan_bank_{bank_index}",
            f"    .type sssvnx_dan_bank_{bank_index}, %object",
            f"    .size sssvnx_dan_bank_{bank_index}, 0x{capacity:X}",
            f"sssvnx_dan_bank_{bank_index}:",
            f"    .zero 0x{capacity:X}",
            "",
        ])
    for clip in model["clips"]:
        base = clip["segment_symbol"].lstrip("_")
        start_alias = f"__{base}SegmentStart"
        end_alias = f"__{base}SegmentDataEnd"
        bank_index = clip.get("bank")
        valid_banks = {int(bank["index"]) for bank in model["banks"]}
        if not isinstance(bank_index, int) or bank_index not in valid_banks:
            raise ValueError(
                f"clip {clip.get('index')}: missing or invalid bank index {bank_index!r}")
        bank_symbol = f"sssvnx_dan_bank_{bank_index}"
        lines.extend([
            f"    .set {start_alias}, {bank_symbol}",
            f"    .globl {start_alias}",
            f"    .type {start_alias}, %object",
            f"    .size {start_alias}, 0",
            f"    .set {end_alias}, {bank_symbol} + 0x{int(clip['data_end']):X}",
            f"    .globl {end_alias}",
            f"    .type {end_alias}, %object",
            f"    .size {end_alias}, 0",
            "",
        ])
    return "\n".join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", required=True)
    parser.add_argument("--rom", required=True)
    parser.add_argument("--table", required=True)
    parser.add_argument("--out-c", required=True)
    parser.add_argument("--out-s", required=True)
    args = parser.parse_args(argv)
    model = build_clips(args.sssv, args.rom, args.table)
    c_text = emit_dan_c(model)
    s_text = emit_dan_ram_s(model)
    out_c = Path(args.out_c)
    out_s = Path(args.out_s)
    out_c.parent.mkdir(parents=True, exist_ok=True)
    out_s.parent.mkdir(parents=True, exist_ok=True)
    out_c.write_text(c_text, encoding="utf-8", newline="\n")
    out_s.write_text(s_text, encoding="utf-8", newline="\n")
    generated = sum(1 for clip in model["clips"] if clip.get("source_kind") == "raw")
    sizes = ",".join(f"0x{bank['capacity']:X}" for bank in model["banks"])
    print(f"SSSV_NATIVE_DAN clips={len(model['clips'])} generated={generated} "
          f"banks={len(model['banks'])} bank_sizes={sizes}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
