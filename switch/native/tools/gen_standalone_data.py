#!/usr/bin/env python3
"""Generate typed writable C definitions for the standalone 0x7C79C0 data group.

The pinned mkst/sssv tree carries the 16-byte data interval
``[0x7C79C0, 0x7C79D0)`` only as raw Splat assembly
(``asm/data/7C79C0.data.s``), referenced by ``sssv.us.ld``. The native build
does not assemble pinned ``asm/data`` files, so once the overlay-2 entry is
referenced these four symbols are genuinely undefined.

This tool parses the verified pinned assembly source (never the ROM), checks
its labels/offsets/widths/padding against the layout pinned by the C
consumers, and emits typed writable C definitions into the build-owned stage.
It is deliberately generic over the schema so synthetic nonzero, signed and
padded fixtures exercise the same decoder/emitter without ROM-derived bytes.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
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

WIDTHS = {"u8": 1, "s16": 2, "u16": 2}
ASM_WIDTHS = {"byte": 1, "short": 2, "word": 4}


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


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--asm", required=True)
    parser.add_argument("--out", required=True)
    args = parser.parse_args(argv)
    asm_path = Path(args.asm)
    parsed = parse_asm(asm_path.read_text(encoding="utf-8"), SCHEMA_7C79C0)
    source = emit_c(parsed["raw"], SCHEMA_7C79C0, str(asm_path))
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(source, encoding="utf-8", newline="\n")
    print(f"SSSV_NATIVE_STANDALONE_DATA region=0x{SCHEMA_7C79C0['rom_start']:X}-"
          f"0x{SCHEMA_7C79C0['rom_end']:X} symbols={len(SCHEMA_7C79C0['fields'])} "
          f"bytes={len(parsed['raw'])} sha256={hashlib.sha256(parsed['raw']).hexdigest().upper()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
