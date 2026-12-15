#!/usr/bin/env python3
"""Generate typed writable C definitions for pinned bare-asm data intervals.

Two intervals are handled:

* ``7C79C0`` - the 16-byte terminal state interval carried only as pinned
  ``asm/data/7C79C0.data.s`` (four independent scalar objects plus explicit
  alignment padding).
* ``7C6F90`` - the ``struct107[68]`` animal-stats table carried only as pinned
  ``asm/data/7C6F90.data.s``. The real symbol extent is 0x440 bytes: 68 rows of
  seven signed s16 fields (stride 0x0E, 0x3B8 bytes) followed by 0x88 verified
  trailing bytes. The remainder is emitted verbatim, never inked into invented
  rows or a 16-byte row stride.

The tools parse the verified pinned assembly source (never the ROM), check
labels/offsets/widths/bytes against the pinned layout, and emit typed writable
C definitions into the build-owned stage. Synthetic nonzero, signed, shared
and padded fixtures exercise the same decoders without ROM-derived data.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import struct
import sys
from pathlib import Path

FIELDS_7C79C0 = (
    {"name": "D_803B6310_7C79C0", "kind": "u16", "ctype": "uint16_t",
     "offset": 0, "size": 2, "slot_size": 4},
    {"name": "gTerminalFadeStep", "kind": "s16", "ctype": "int16_t",
     "offset": 4, "size": 2, "slot_size": 4},
    {"name": "gTerminalPhase", "kind": "u8", "ctype": "uint8_t",
     "offset": 8, "size": 1, "slot_size": 4},
    {"name": "gTerminalTransitionCounter", "kind": "u8", "ctype": "uint8_t",
     "offset": 12, "size": 1, "slot_size": 4},
)

SCHEMA_7C79C0 = {
    "name": "standalone_data_7C79C0",
    "rom_start": 0x7C79C0,
    "rom_end": 0x7C79D0,
    "vram_start": 0x803B6310,
    "total_size": 16,
    "fields": list(FIELDS_7C79C0),
    "padding_spans": [(2, 4), (6, 8), (9, 12), (13, 16)],
}

ROW_FIELDS_7C6F90 = (
    {"name": "unk0", "offset": 0, "kind": "s16", "ctype": "int16_t", "size": 2},
    {"name": "unk2", "offset": 2, "kind": "s16", "ctype": "int16_t", "size": 2},
    {"name": "unk4", "offset": 4, "kind": "s16", "ctype": "int16_t", "size": 2},
    {"name": "unk6", "offset": 6, "kind": "s16", "ctype": "int16_t", "size": 2},
    {"name": "unk8", "offset": 8, "kind": "s16", "ctype": "int16_t", "size": 2},
    {"name": "unkA", "offset": 0xA, "kind": "s16", "ctype": "int16_t", "size": 2},
    {"name": "unkC", "offset": 0xC, "kind": "s16", "ctype": "int16_t", "size": 2},
)

SCHEMA_7C6F90 = {
    "name": "standalone_array_7C6F90",
    "kind": "array",
    "rom_start": 0x7C6F90,
    "rom_end": 0x7C73D0,
    "vram_start": 0x803B58E0,
    "label": "D_803B58E0_7C6F90",
    "array_ctype": "struct107",
    "rows": 68,
    "stride": 14,
    "total_size": 0x440,
    "array_bytes": 0x3B8,
    "remainder_bytes": 0x88,
    "row_fields": list(ROW_FIELDS_7C6F90),
}

WIDTHS = {"u8": 1, "s16": 2, "u16": 2}
ASM_WIDTHS = {"byte": 1, "short": 2, "word": 4}
_ARRAY_KIND_WIDTHS = {"u8": 1, "s8": 1, "u16": 2, "s16": 2, "u32": 4, "s32": 4}


def _validate_schema(schema):
    total = schema.get("total_size")
    fields = schema.get("fields")
    if not isinstance(total, int) or total <= 0 or not isinstance(fields, list) or not fields:
        raise ValueError("schema needs a positive total_size and fields")
    covered = [False] * total
    spans = []
    for field in fields:
        kind = field.get("kind")
        if kind not in WIDTHS:
            raise ValueError(f"unknown field kind: {kind!r}")
        size = field.get("size")
        if size != WIDTHS[kind]:
            raise ValueError(f"{field.get('name')}: type/size mismatch")
        offset = field.get("offset")
        slot = field.get("slot_size", size)
        if not isinstance(offset, int) or not isinstance(slot, int):
            raise ValueError(f"{field.get('name')}: bad offset/slot")
        if offset < 0 or slot < size or offset + slot > total:
            raise ValueError(f"{field.get('name')}: out of range")
        for i in range(offset, offset + slot):
            if covered[i]:
                raise ValueError(f"overlapping field at offset {i}")
            covered[i] = True
        if slot > size:
            spans.append((offset + size, offset + slot))
    if not all(covered):
        raise ValueError("schema layout does not cover every byte")
    spans.sort()
    if "padding_spans" in schema and [tuple(x) for x in schema["padding_spans"]] != spans:
        raise ValueError("schema padding_spans disagree with field layout")
    return spans


def _validate_array_schema(schema):
    if schema.get("kind") != "array":
        raise ValueError("not an array schema")
    rows = schema.get("rows")
    stride = schema.get("stride")
    array_bytes = schema.get("array_bytes")
    remainder_bytes = schema.get("remainder_bytes")
    total_size = schema.get("total_size")
    for label, value in (("rows", rows), ("stride", stride), ("array_bytes", array_bytes),
                         ("remainder_bytes", remainder_bytes), ("total_size", total_size)):
        if not isinstance(value, int) or value < 0:
            raise ValueError(f"array schema needs a non-negative integer {label}")
    if rows <= 0 or stride <= 0 or remainder_bytes <= 0:
        raise ValueError("array schema has invalid dimensions (remainder must be > 0)")
    if array_bytes != rows * stride:
        raise ValueError("array schema array_bytes != rows * stride")
    if total_size != array_bytes + remainder_bytes:
        raise ValueError("array schema total_size != array_bytes + remainder_bytes")
    if schema.get("rom_end") - schema.get("rom_start") != total_size:
        raise ValueError("array schema ROM range disagrees with total_size")
    fields = schema.get("row_fields")
    if not isinstance(fields, list) or not fields:
        raise ValueError("array schema needs row_fields")
    covered = [False] * stride
    for field in fields:
        kind = field.get("kind")
        if kind not in _ARRAY_KIND_WIDTHS:
            raise ValueError(f"unknown array row field kind: {kind!r}")
        size = field.get("size", _ARRAY_KIND_WIDTHS[kind])
        if size != _ARRAY_KIND_WIDTHS[kind]:
            raise ValueError(f"{field.get('name')}: type/size mismatch")
        offset = field.get("offset")
        if not isinstance(offset, int) or offset < 0 or offset + size > stride:
            raise ValueError(f"{field.get('name')}: out of row stride")
        for i in range(offset, offset + size):
            if covered[i]:
                raise ValueError(f"overlapping array row field at offset {i}")
            covered[i] = True
    if not all(covered):
        raise ValueError("array row_fields do not cover the full stride")
    return fields


def decode_region(raw: bytes, schema=SCHEMA_7C79C0):
    """Decode a raw big-endian N64 data region into typed field values."""
    spans = _validate_schema(schema)
    total = schema["total_size"]
    if not isinstance(raw, (bytes, bytearray)) or len(raw) != total:
        raise ValueError(
            f"raw region must be exactly {total} bytes (got {len(raw) if raw is not None else 'none'})")
    raw = bytes(raw)
    fields = []
    for field in schema["fields"]:
        offset = field["offset"]
        size = field["size"]
        chunk = raw[offset:offset + size]
        value = int.from_bytes(chunk, "big")
        kind = field["kind"]
        if kind == "s16" and value & 0x8000:
            value -= 0x10000
        fields.append({
            "name": field["name"],
            "kind": kind,
            "offset": offset,
            "size": size,
            "value": value,
            "bytes": chunk,
        })
    padding_spans = spans
    padding_bytes = [list(raw[start:end]) for start, end in padding_spans]
    return {
        "raw": raw,
        "fields": fields,
        "padding_spans": padding_spans,
        "padding_bytes": padding_bytes,
    }


_DLABEL_RE = re.compile(r"^\s*dlabel\s+([A-Za-z_][A-Za-z0-9_]*)\s*$")
_ENDLABEL_RE = re.compile(r"^\s*enddlabel\s+([A-Za-z_][A-Za-z0-9_]*)\s*$")
_DIRECTIVE_RE = re.compile(
    r"^\s*/\*\s*([0-9A-Fa-f]{6})\s+([0-9A-Fa-f]{8})(?:\s+[0-9A-Fa-f]+)?\s*\*/\s*"
    r"\.(byte|short|word)\s+0x([0-9A-Fa-f]+)\s*$")


def parse_asm(text: str, schema=SCHEMA_7C79C0):
    """Parse the pinned Splat data assembly and verify its layout schema."""
    _validate_schema(schema)
    labels = []
    raw = bytearray()
    current = None
    directives = []
    for original in text.splitlines():
        line = original.rstrip("\r")
        m = _DLABEL_RE.match(line)
        if m:
            if current is not None:
                raise ValueError("nested dlabel: " + m.group(1))
            current = {"name": m.group(1), "start": len(raw), "bytes": bytearray()}
            continue
        m = _ENDLABEL_RE.match(line)
        if m:
            if current is None or m.group(1) != current["name"]:
                raise ValueError("mismatched enddlabel: " + m.group(1))
            labels.append((current["name"], current["start"], len(current["bytes"])))
            raw.extend(current["bytes"])
            current = None
            continue
        m = _DIRECTIVE_RE.match(line)
        if m:
            if current is None:
                raise ValueError("directive outside dlabel: " + line.strip())
            rom_off = int(m.group(1), 16)
            vram = int(m.group(2), 16)
            width = ASM_WIDTHS[m.group(3)]
            value = int(m.group(4), 16)
            expected_off = schema["rom_start"] + len(raw) + len(current["bytes"])
            if rom_off != expected_off:
                raise ValueError(
                    f"asm ROM offset mismatch: {rom_off:#x} != {expected_off:#x}")
            expected_vram = schema["vram_start"] + (len(raw) + len(current["bytes"]))
            if vram != expected_vram:
                raise ValueError(f"asm VRAM offset mismatch: {vram:#x} != {expected_vram:#x}")
            if value >= (1 << (8 * width)):
                raise ValueError(f"directive value 0x{value:x} does not fit width {width}")
            current["bytes"].extend(value.to_bytes(width, "big"))
            directives.append((current["name"], rom_off, width, value))
            continue
    if current is not None:
        raise ValueError("unterminated dlabel: " + current["name"])
    fields = schema["fields"]
    if len(labels) != len(fields):
        raise ValueError(f"label count {len(labels)} != schema fields {len(fields)}")
    for label, field in zip(labels, fields):
        name, start, length = label
        if name != field["name"]:
            raise ValueError(f"label mismatch: {name} != {field['name']}")
        if start != field["offset"]:
            raise ValueError(f"{name}: offset {start} != {field['offset']}")
        if length != field.get("slot_size", field["size"]):
            raise ValueError(f"{name}: extent {length} != {field.get('slot_size', field['size'])}")
    if len(raw) != schema["total_size"]:
        raise ValueError(f"asm region length {len(raw)} != {schema['total_size']}")
    return {"labels": labels, "raw": bytes(raw), "directives": directives}


def parse_asm_region(text: str, rom_start: int, vram_start: int, total_size: int):
    """Parse a multi-label Splat data assembly interval with checked offsets.

    The parser accepts mixed .byte/.short/.word/.float/.asciz directives and
    .align fill. Every directive must carry the exact ROM and VRAM offset of
    the bytes already emitted; labels must be unique and inside the interval.
    It returns the raw bytes, ordered label offsets, and directive records.
    """
    if not isinstance(total_size, int) or total_size <= 0:
        raise ValueError("region total_size must be positive")
    raw = bytearray()
    labels = {}
    label_order = []
    directives = []
    open_labels = []
    for line_no, original in enumerate(text.splitlines(), 1):
        line = original.rstrip("\r")
        stripped = line.strip()
        if not stripped or stripped.startswith((".include", ".section")):
            continue
        if stripped.startswith("/*") and stripped.endswith("*/"):
            # Bare Hex-encoded alignment comments (e.g. /* 3F000000 */) are
            # tool annotations; .align directives carry the actual padding.
            continue
        if stripped.startswith("nonmatching "):
            continue
        m = re.match(r"^(?:dlabel|glabel)\s+([A-Za-z_]\w*)$", stripped)
        if m:
            name = m.group(1)
            if name in labels:
                raise ValueError(f"line {line_no}: duplicate label {name}")
            if len(raw) >= total_size:
                raise ValueError(f"line {line_no}: label {name} outside interval")
            labels[name] = len(raw)
            label_order.append(name)
            open_labels.append(name)
            continue
        m = re.match(r"^end(?:dlabel|glabel)(?:\s+([A-Za-z_]\w*))?$", stripped)
        if m:
            name = m.group(1)
            if name is not None:
                if name not in labels or name not in open_labels:
                    raise ValueError(f"line {line_no}: unknown enddlabel {name}")
                # Close the named label and any nested labels opened inside
                # it (spimdisasm emits overlapping nested dlabels in 2CB20).
                start_index = open_labels.index(name)
                for closed in open_labels[start_index:]:
                    open_labels.remove(closed)
            continue
        m = re.match(r"^\.align\s+(\d+)$", stripped)
        if m:
            exponent = int(m.group(1))
            if exponent > 16:
                raise ValueError(f"line {line_no}: implausible .align {exponent}")
            align = 1 << exponent
            while len(raw) % align:
                raw.append(0)
            if len(raw) > total_size:
                raise ValueError(f"line {line_no}: alignment exceeds interval")
            continue
        m = re.match(
            r"^/\*\s*([0-9A-Fa-f]+)\s+([0-9A-Fa-f]+)"
            r"(?:\s+([0-9A-Fa-f]+))?\s*\*/\s*"
            r"\.(byte|short|word|float|double|asciz|ascii)\s+(.*)$", stripped)
        if not m:
            raise ValueError(f"line {line_no}: unsupported asm line: {stripped[:80]}")
        rom_off = int(m.group(1), 16)
        vram = int(m.group(2), 16)
        comment_value = m.group(3)
        kind = m.group(4)
        arg = m.group(5).strip()
        expected_off = rom_start + len(raw)
        if rom_off != expected_off:
            raise ValueError(
                f"line {line_no}: ROM offset 0x{rom_off:X} != 0x{expected_off:X}")
        expected_vram = vram_start + len(raw)
        if vram != expected_vram:
            raise ValueError(
                f"line {line_no}: VRAM offset 0x{vram:X} != 0x{expected_vram:X}")
        if kind in ("byte", "short", "word", "float", "double"):
            if kind in ("byte", "short", "word"):
                width = {"byte": 1, "short": 2, "word": 4}[kind]
                if not re.fullmatch(r"0[xX][0-9A-Fa-f]+|\d+", arg):
                    raise ValueError(f"line {line_no}: bad integer {arg!r}")
                value = int(arg, 0)
                if value < 0 or value >= (1 << (8 * width)):
                    raise ValueError(f"line {line_no}: value does not fit width")
                chunk = value.to_bytes(width, "big")
            elif kind == "float":
                token = arg.split("<")[0].strip()
                if token.endswith(("f", "F")):
                    token = token[:-1]
                value = float(token)
                chunk = struct.pack(">f", value)
                value = int.from_bytes(chunk, "big")
                width = 4
            else:
                token = arg.split("<")[0].strip()
                if token.endswith(("f", "F")):
                    token = token[:-1]
                value = float(token)
                chunk = struct.pack(">d", value)
                value = int.from_bytes(chunk, "big")
                width = 8
            if comment_value is not None and kind in ("byte", "short", "word"):
                if int(comment_value, 16) != value:
                    raise ValueError(
                        f"line {line_no}: comment value disagrees with directive")
            raw.extend(chunk)
            directives.append((kind, rom_off, width, value))
        else:
            strings = re.findall(r'"((?:\\.|[^"\\])*)"', arg)
            if not strings:
                raise ValueError(f"line {line_no}: invalid string directive")
            def _decode(seq):
                out = bytearray()
                i = 0
                while i < len(seq):
                    ch = seq[i]
                    if ch != "\\":
                        out.extend(ch.encode("latin-1"))
                        i += 1
                        continue
                    i += 1
                    if i >= len(seq):
                        raise ValueError("trailing backslash")
                    esc = seq[i]
                    mapping = {"n": 10, "r": 13, "t": 9, "\\": 92, '"': 34, "'": 39}
                    if esc in mapping:
                        out.append(mapping[esc])
                        i += 1
                    elif esc in "01234567":
                        digits = esc
                        i += 1
                        while i < len(seq) and len(digits) < 3 and seq[i] in "01234567":
                            digits += seq[i]
                            i += 1
                        out.append(int(digits, 8) & 0xFF)
                    elif esc == "x":
                        digits = ""
                        i += 1
                        while i < len(seq) and re.match(r"[0-9A-Fa-f]", seq[i]):
                            digits += seq[i]
                            i += 1
                        if not digits:
                            raise ValueError("empty hex escape")
                        out.append(int(digits, 16) & 0xFF)
                    else:
                        out.extend(esc.encode("latin-1"))
                        i += 1
                return bytes(out)
            chunk = bytearray()
            for chunk_text in strings:
                chunk.extend(_decode(chunk_text))
                if kind == "asciz":
                    chunk.append(0)
            chunk = bytes(chunk)
            raw.extend(chunk)
            directives.append((kind, rom_off, len(chunk), None))
        if len(raw) > total_size:
            raise ValueError(f"line {line_no}: directives exceed interval")
    if len(raw) != total_size:
        raise ValueError(
            f"region length {len(raw)} != expected {total_size}")
    if open_labels:
        raise ValueError(f"unterminated dlabel: {open_labels[-1]}")
    return {
        "raw": bytes(raw),
        "labels": labels,
        "label_order": label_order,
        "directives": directives,
    }


def parse_asm_array(text: str, schema=SCHEMA_7C6F90):
    """Parse a single-label pinned Splat array interval of ``.short`` values."""
    _validate_array_schema(schema)
    label_name = schema["label"]
    labels = []
    raw = bytearray()
    directives = []
    current = None
    for original in text.splitlines():
        line = original.rstrip("\r")
        m = _DLABEL_RE.match(line)
        if m:
            if current is not None:
                raise ValueError("nested dlabel: " + m.group(1))
            if m.group(1) != label_name:
                raise ValueError(f"unexpected dlabel {m.group(1)} != {label_name}")
            existing = len(raw) + len(current["bytes"]) if current is not None else len(raw)
            current = {"name": m.group(1), "start": existing, "bytes": bytearray()}
            continue
        m = _ENDLABEL_RE.match(line)
        if m:
            if current is None or m.group(1) != current["name"] or m.group(1) != label_name:
                raise ValueError("mismatched enddlabel: " + m.group(1))
            labels.append((current["name"], current["start"], len(current["bytes"])))
            raw.extend(current["bytes"])
            current = None
            continue
        m = _DIRECTIVE_RE.match(line)
        if m:
            if current is None:
                raise ValueError("directive outside dlabel: " + line.strip())
            rom_off = int(m.group(1), 16)
            vram = int(m.group(2), 16)
            kind = m.group(3)
            width = ASM_WIDTHS[kind]
            value = int(m.group(4), 16)
            if kind != "short":
                raise ValueError(f"array directive must be .short: {line.strip()}")
            cursor = len(raw) + len(current["bytes"])
            expected_off = schema["rom_start"] + cursor
            if expected_off + width > schema["rom_end"]:
                raise ValueError(f"array directive exceeds interval extent: {line.strip()}")
            if rom_off != expected_off:
                raise ValueError(
                    f"asm ROM offset mismatch: {rom_off:#x} != {expected_off:#x}")
            expected_vram = schema["vram_start"] + cursor
            if vram != expected_vram:
                raise ValueError(f"asm VRAM offset mismatch: {vram:#x} != {expected_vram:#x}")
            if value >= (1 << (8 * width)):
                raise ValueError(f"directive value 0x{value:x} does not fit width {width}")
            current["bytes"].extend(value.to_bytes(width, "big"))
            directives.append((current["name"], rom_off, width, value))
            continue
    if current is not None:
        raise ValueError("unterminated dlabel: " + current["name"])
    if len(labels) != 1:
        raise ValueError(f"array expects one dlabel, found {len(labels)}")
    name, start, length = labels[0]
    if name != label_name:
        raise ValueError(f"label mismatch: {name} != {label_name}")
    if start != 0 or length != schema["total_size"]:
        raise ValueError(
            f"array label extent {start}+{length} != {schema['total_size']}")
    if len(raw) != schema["total_size"]:
        raise ValueError(f"asm array length {len(raw)} != {schema['total_size']}")
    decoded = decode_array(bytes(raw), schema)
    return {
        "label": name,
        "labels": labels,
        "raw": bytes(raw),
        "rows": decoded["rows"],
        "remainder": decoded["remainder"],
        "directives": directives,
    }


def verify_7C6F90_boundaries(sssv_root, schema=SCHEMA_7C6F90):
    """Verify the pinned YAML metadata and ld boundaries for the 7C6F90 data."""
    _validate_array_schema(schema)
    root = Path(sssv_root)
    yaml_path = root / "sssv.us.yaml"
    ld_path = root / "sssv.us.ld"
    if not yaml_path.is_file() or not ld_path.is_file():
        raise ValueError("missing pinned sssv.us.yaml or sssv.us.ld")
    entries = []
    for line_no, raw_line in enumerate(
            yaml_path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
        stripped = raw_line.strip()
        if not stripped.startswith("- ["):
            continue
        end = stripped.find("]")
        if end < 0:
            continue
        parts = [part.strip() for part in stripped[3:end].split(",")]
        if len(parts) < 2:
            continue
        try:
            offset = int(parts[0], 0)
        except ValueError:
            continue
        entries.append((line_no, offset, parts[1]))
    matches = [(index, entry) for index, entry in enumerate(entries)
               if entry[1] == schema["rom_start"]]
    if len(matches) != 1:
        raise ValueError(
            f"expected exactly one YAML list entry at 0x{schema['rom_start']:X}, "
            f"got {len(matches)}")
    index, (line_no, _offset, kind) = matches[0]
    if kind != "data":
        raise ValueError(
            f"YAML entry at 0x{schema['rom_start']:X} line {line_no} has type {kind!r}, "
            "expected 'data'")
    if index + 1 >= len(entries):
        raise ValueError("YAML entry for 7C6F90 has no following boundary entry")
    next_line, next_offset, _next_kind = entries[index + 1]
    if next_offset != schema["rom_end"]:
        raise ValueError(
            f"next YAML boundary at line {next_line} is 0x{next_offset:X}, "
            f"expected 0x{schema['rom_end']:X}")
    ld_text = ld_path.read_text(encoding="utf-8", errors="replace")
    label_match = re.search(r"(?m)^\s*_7C6F90_data__s\s*=\s*\.\s*;\s*$", ld_text)
    object_match = re.search(
        r"(?m)^\s*build/asm/data/7C6F90\.data\.s\.o\(\.data\*\)\s*;\s*$", ld_text)
    if label_match is None or object_match is None:
        raise ValueError("ld script missing 7C6F90 asm label/object reference")
    if label_match.start() > object_match.start():
        raise ValueError("ld script 7C6F90 label follows its object reference")
    return {"rom_start": schema["rom_start"], "rom_end": schema["rom_end"],
            "vram_start": schema["vram_start"], "label": schema["label"]}


def decode_array(raw, schema=SCHEMA_7C6F90):
    """Decode a raw big-endian array interval with an explicit row stride."""
    fields = _validate_array_schema(schema)
    total = schema["total_size"]
    if not isinstance(raw, (bytes, bytearray)) or len(raw) != total:
        raise ValueError(
            f"raw array must be exactly {total} bytes "
            f"(got {len(raw) if raw is not None else 'none'})")
    raw = bytes(raw)
    rows = []
    stride = schema["stride"]
    for row_index in range(schema["rows"]):
        start = row_index * stride
        row = []
        for field in fields:
            offset = start + field["offset"]
            size = field.get("size", _ARRAY_KIND_WIDTHS[field["kind"]])
            chunk = raw[offset:offset + size]
            signed = field["kind"].startswith("s")
            row.append(int.from_bytes(chunk, "big", signed=signed))
        rows.append(row)
    array_bytes = schema["array_bytes"]
    return {
        "raw": raw,
        "rows": rows,
        "remainder": raw[array_bytes:],
    }


def _hex_bytes(data):
    return ", ".join(f"0x{b:02X}U" for b in data)


def emit_c(raw: bytes, schema=SCHEMA_7C79C0, source_name: str = "source") -> str:
    """Emit writable typed C definitions preserving field values and padding."""
    decoded = decode_region(raw, schema)
    total = schema["total_size"]
    digest = hashlib.sha256(decoded["raw"]).hexdigest().upper()
    lines = [
        "/* Generated by gen_standalone_data.py. Do not edit. */",
        f"/* Source: {source_name} */",
        f"/* Region: 0x{schema['rom_start']:X}-0x{schema['rom_end']:X} "
        f"({total} bytes, SHA-256 {digest}) */",
        "#include <stdint.h>",
        "",
        "#if defined(__GNUC__)",
        "#define SSSVNX_DATA_SECTION(name) __attribute__((used, section(name), aligned(1)))",
        "#else",
        "#define SSSVNX_DATA_SECTION(name)",
        "#endif",
        "",
        f'#define SSSVNX_DATA_SECTION_NAME ".data.sssvnx_{schema["name"]}"',
        "",
    ]
    section = 'SSSVNX_DATA_SECTION(SSSVNX_DATA_SECTION_NAME)'
    by_offset = {f["offset"]: f for f in decoded["fields"]}
    padding_by_span = list(zip(decoded["padding_spans"], decoded["padding_bytes"]))
    cursor = 0
    pad_index = 0
    for field in decoded["fields"]:
        offset = field["offset"]
        while cursor < offset:
            span, pbytes = padding_by_span[pad_index]
            start, end = span
            if start != cursor or end > offset:
                raise ValueError("internal padding emission mismatch")
            comment_hex = "".join(f"{b:02X}" for b in pbytes)
            lines.append(f"/* padding [0x{cursor:X},0x{end:X}) = 0x{comment_hex} */")
            lines.append(section)
            lines.append(f"uint8_t sssvnx_pad_{cursor:04X}[{len(pbytes)}] = "
                         f"{{{_hex_bytes(pbytes)}}};")
            lines.append("")
            cursor = end
            pad_index += 1
        if offset != cursor:
            raise ValueError("internal field order mismatch")
        kind = field["kind"]
        ctype = by_offset[offset].get("ctype") or {
            "u8": "uint8_t", "s16": "int16_t", "u16": "uint16_t"}[kind]
        value = field["value"]
        if kind == "u16":
            literal = f"0x{value:04X}U"
        elif kind == "u8":
            literal = f"0x{value:02X}U"
        else:
            literal = str(value) if value < 0 else f"0x{value:04X}"
        lines.append(section)
        lines.append(f"{ctype} {field['name']} = {literal};")
        lines.append("")
        cursor = offset + field["size"] + (field.get("slot_size", field["size"]) - field["size"])
    while cursor < total:
        span, pbytes = padding_by_span[pad_index]
        start, end = span
        if start != cursor:
            raise ValueError("internal trailing padding mismatch")
        comment_hex = "".join(f"{b:02X}" for b in pbytes)
        lines.append(f"/* padding [0x{cursor:X},0x{end:X}) = 0x{comment_hex} */")
        lines.append(section)
        lines.append(f"uint8_t sssvnx_pad_{cursor:04X}[{len(pbytes)}] = "
                     f"{{{_hex_bytes(pbytes)}}};")
        lines.append("")
        cursor = end
        pad_index += 1
    if cursor != total or pad_index != len(padding_by_span):
        raise ValueError("emitted layout does not cover the region")
    return "\n".join(lines)


def emit_array_c(raw_or_decoded, schema=SCHEMA_7C6F90, source_name: str = "source") -> str:
    """Emit the typed struct array plus its explicit verified remainder bytes."""
    _validate_array_schema(schema)
    if isinstance(raw_or_decoded, (bytes, bytearray)):
        decoded = decode_array(raw_or_decoded, schema)
    elif isinstance(raw_or_decoded, dict):
        if "raw" not in raw_or_decoded:
            raise ValueError("decoded array is missing raw bytes")
        decoded = decode_array(raw_or_decoded["raw"], schema)
    else:
        raise ValueError("emit_array_c needs raw bytes or a decoded array")
    raw = decoded["raw"]
    rows = decoded["rows"]
    remainder = decoded["remainder"]
    total = schema["total_size"]
    digest = hashlib.sha256(raw).hexdigest().upper()
    ctype = schema["array_ctype"]
    label = schema["label"]
    lines = [
        "/* Generated by gen_standalone_data.py. Do not edit. */",
        f"/* Source: {source_name} */",
        f"/* Region: 0x{schema['rom_start']:X}-0x{schema['rom_end']:X} "
        f"({total} bytes, SHA-256 {digest}) */",
        f"/* Typed array: {ctype}[{schema['rows']}] stride=0x{schema['stride']:X} "
        f"({schema['array_bytes']} bytes); remainder={schema['remainder_bytes']} bytes */",
        "#include <stdint.h>",
        "#include <ultra64.h>",
        '#include "common.h"',
        "",
        f'_Static_assert(sizeof({ctype}) == {schema["stride"]}, '
        f'"{ctype} stride must be {schema["stride"]} bytes");',
        "",
        "#if defined(__GNUC__)",
        "#define SSSVNX_DATA_SECTION_ALIGNED(name, align) "
        "__attribute__((used, section(name), aligned(align)))",
        "#else",
        "#define SSSVNX_DATA_SECTION_ALIGNED(name, align)",
        "#endif",
        "",
        f'#define SSSVNX_STANDALONE_SECTION ".data.sssvnx_{schema["name"]}"',
        "",
        "SSSVNX_DATA_SECTION_ALIGNED(SSSVNX_STANDALONE_SECTION, 2)",
        f"{ctype} {label}[{schema['rows']}] = {{",
    ]
    for row in rows:
        lines.append("    { " + ", ".join(str(value) for value in row) + " },")
    lines.append("};")
    lines.append("")
    lines.append("/* Verified remainder bytes after the typed rows (preserved verbatim). */")
    lines.append("SSSVNX_DATA_SECTION_ALIGNED(SSSVNX_STANDALONE_SECTION, 1)")
    lines.append(f"uint8_t sssvnx_standalone_{schema['rom_start']:X}_remainder"
                 f"[0x{schema['remainder_bytes']:X}] = {{")
    for offset in range(0, len(remainder), 12):
        chunk = remainder[offset:offset + 12]
        lines.append("    " + _hex_bytes(chunk) + ",")
    lines.append("};")
    lines.append("")
    return "\n".join(lines)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--asm", required=True)
    parser.add_argument("--out", required=True)
    parser.add_argument("--group", choices=("7C79C0", "7C6F90"), default="7C79C0")
    parser.add_argument("--sssv", default="")
    args = parser.parse_args(argv)
    asm_path = Path(args.asm)
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    if args.group == "7C6F90":
        if not args.sssv:
            raise SystemExit("gen_standalone_data: --group 7C6F90 requires --sssv <pin>")
        verify_7C6F90_boundaries(args.sssv, SCHEMA_7C6F90)
        parsed = parse_asm_array(asm_path.read_text(encoding="utf-8"), SCHEMA_7C6F90)
        source = emit_array_c(parsed["raw"], SCHEMA_7C6F90, str(asm_path))
        out_path.write_text(source, encoding="utf-8", newline="\n")
        print(f"SSSV_NATIVE_STANDALONE_DATA group=7C6F90 region=0x{SCHEMA_7C6F90['rom_start']:X}-"
              f"0x{SCHEMA_7C6F90['rom_end']:X} rows={SCHEMA_7C6F90['rows']} "
              f"stride=0x{SCHEMA_7C6F90['stride']:X} bytes={len(parsed['raw'])} "
              f"remainder={SCHEMA_7C6F90['remainder_bytes']} "
              f"sha256={hashlib.sha256(parsed['raw']).hexdigest().upper()}")
        return 0
    parsed = parse_asm(asm_path.read_text(encoding="utf-8"), SCHEMA_7C79C0)
    source = emit_c(parsed["raw"], SCHEMA_7C79C0, str(asm_path))
    out_path.write_text(source, encoding="utf-8", newline="\n")
    print(f"SSSV_NATIVE_STANDALONE_DATA region=0x{SCHEMA_7C79C0['rom_start']:X}-"
          f"0x{SCHEMA_7C79C0['rom_end']:X} symbols={len(SCHEMA_7C79C0['fields'])} "
          f"bytes={len(parsed['raw'])} sha256={hashlib.sha256(parsed['raw']).hexdigest().upper()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
