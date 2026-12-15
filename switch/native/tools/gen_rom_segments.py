#!/usr/bin/env python3
"""Generate the ROM layout symbols for the native SSSV source route (M04A N04).

The pinned mkst/sssv code addresses ROM data through linker symbols such as
`_fontsSegmentRomStart` / `_fontsSegmentRomEnd`. In the original build those are
absolute linker values equal to byte offsets in the cartridge image; the C code
declares them as `extern Addr` (an array type) and passes the *value* to
`dma_read`. They are not C objects.

This script derives the complete top-level segment table from the pinned Splat
metadata (`sssv.us.yaml`), cross-checks every published value in
`symbol_addrs.us.txt`, validates the ranges against the verified ROM, and emits
an assembly file of absolute `.set` symbols plus an asset table for the image
generator.

Exit status is non-zero on any inconsistency. Nothing is derived by guessing a
name: a segment start is used from the yaml, and a published symbol value that
disagrees fails the run.

Usage:
  gen_rom_segments.py --sssv <checkout> --rom <rom.z64> --out-dir <dir> \
      [--expected-xxh3 <hex>] [--link-log <build-log>]
"""

import argparse
import hashlib
import json
import os
import re
import sys

IDENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
BPP = {"rgba16": 16, "rgba32": 32, "i4": 4, "i8": 8, "ia16": 16, "ci4": 4, "ci8": 8}
RNC_FORMATS = {"rgba16", "rgba32", "i4", "i8", "ia16", "ci4", "ci8"}


def ensure(condition, message):
    if not condition:
        raise SystemExit("gen_rom_segments: " + message)


def strip_comment(text):
    index = text.find("#")
    return text[:index] if index >= 0 else text


def parse_scalar(value):
    value = value.strip().strip('"').strip("'").rstrip(",")
    if value.startswith("0x") or value.startswith("0X"):
        return int(value, 16)
    if value.isdigit():
        return int(value)
    return value


def parse_list_entry(text):
    """`[0xOFF, type, path, ...]` -> dict; marker-only `[0xOFF]` -> None."""
    match = re.match(r"^\[(.*)\]$", text.strip())
    ensure(match is not None, "cannot parse yaml list entry: " + text)
    parts = []
    current = ""
    for ch in match.group(1):
        if ch == ",":
            parts.append(current)
            current = ""
        else:
            current += ch
    parts.append(current)
    parts = [p.strip() for p in parts if p.strip() != ""]
    if len(parts) < 2:
        return None
    entry = {"start": parse_scalar(parts[0]), "type": parts[1].strip()}
    if len(parts) >= 3:
        entry["path"] = parts[2].strip()
    entry["extra"] = [parse_scalar(p) for p in parts[3:]]
    return entry


def parse_yaml(path):
    """Indentation-aware parser for the subset of Splat yaml this project uses.

    Supported: top-level list entries, `- name:` dicts with `type`, `start`,
    `vram`, `subsegments`, and list/dict subsegment entries.
    """
    top = []
    stack = []  # (indent, container, parent_entry)
    root = top
    started = False
    pending = None

    with open(path, encoding="utf-8", errors="replace") as handle:
        for raw in handle:
            line = raw.rstrip("\n")
            if not line.strip() or line.lstrip().startswith("#"):
                continue
            body = strip_comment(line).rstrip()
            if not body.strip():
                continue
            indent = len(body) - len(body.lstrip(" "))
            text = body.strip()

            if pending is not None:
                pending += " " + text
                if text.endswith("]"):
                    parsed = parse_list_entry(pending)
                    if parsed is not None:
                        (stack[-1][1] if stack else root).append(parsed)
                    pending = None
                continue

            if not started:
                # Only the `segments:` list is relevant; the yaml also carries
                # sha1/name metadata at the same indentation level.
                if indent == 0 and text.startswith("segments:"):
                    started = True
                continue
            if indent == 0:
                continue

            while stack and indent <= stack[-1][0]:
                stack.pop()

            if text.startswith("- "):
                item = text[2:].strip()
                container = stack[-1][1] if stack else root
                if isinstance(container, dict):
                    raise SystemExit("gen_rom_segments: list item under a mapping: " + line)
                if re.match(r"^[A-Za-z_]\w*:\s*", item):
                    key, value = item.split(":", 1)
                    entry = {key.strip(): parse_scalar(value)}
                    container.append(entry)
                    stack.append((indent, entry, entry))
                elif item.startswith("{"):
                    # Multi-line mapping subsegment. The closing brace and any
                    # nested list continuation are ignored by this parser.
                    entry = {}
                    container.append(entry)
                    stack.append((indent, entry, entry))
                else:
                    parsed = parse_list_entry(item) if item.endswith("]") else None
                    if parsed is not None:
                        container.append(parsed)
                    elif item.startswith("[") and not item.endswith("]"):
                        pending = item
                continue

            if ":" not in text:
                continue
            key, value = text.split(":", 1)
            key = key.strip()
            value = value.strip()
            owner = stack[-1][2] if stack else None
            ensure(owner is not None, "yaml key without an owner: " + line)
            if key == "subsegments":
                subs = []
                owner["subsegments"] = subs
                stack.append((indent, subs, owner))
            elif value == "":
                # Nested mapping (e.g. a dict subsegment). Only `subsegments`
                # is meaningful to this generator.
                continue
            else:
                owner[key] = parse_scalar(value)
    return top


def flatten(top):
    segments = []
    assets = []
    for entry in top:
        ensure("start" in entry, "top-level entry without a start offset")
        segments.append(entry)
        if "name" not in entry:
            # A bare top-level asset (e.g. a compressed model). It splits the
            # ROM but has no `_nameSegmentRomStart` symbol of its own.
            if isinstance(entry.get("path"), str) and entry["path"].startswith("img/"):
                entry["parent"] = entry
                assets.append(entry)
            continue
        for sub in entry.get("subsegments", []):
            sub["parent"] = entry
            # The yaml has two forms: `- [off, type, path, ...]` and
            # `- { name: img/..., start: ..., type: ... }`. Normalize the path.
            if not isinstance(sub.get("path"), str) and isinstance(sub.get("name"), str):
                sub["path"] = sub["name"]
            if not sub.get("extra"):
                width = sub.get("width")
                height = sub.get("height")
                if isinstance(width, int) and isinstance(height, int):
                    sub["extra"] = [width, height]
            if sub.get("type") == "rnc" and isinstance(sub.get("format"), str):
                sub.setdefault("extra", [sub["format"]])
            assets.append(sub)
    segments.sort(key=lambda e: e["start"])
    assets.sort(key=lambda e: e["start"])
    return segments, assets


def asset_symbol(asset):
    """Symbol name Splat's asset object would define for this asset.

    The decomp's linker script assigns `img_<path>_<format>__png` (or the RNC
    variant) and links the converted object there. Keep that exact spelling.
    """
    path = asset.get("path")
    if not isinstance(path, str) or not path.startswith("img/"):
        return None
    base = path.replace("/", "_")
    kind = str(asset.get("type"))
    if kind in BPP:
        return "img_%s_%s__png" % (base, kind)
    if kind == "rnc":
        extra = asset.get("extra", [])
        fmt = extra[0] if extra and isinstance(extra[0], str) else None
        if fmt in BPP:
            return "img_%s_%s_rnc_%s__rnc" % (base, fmt, fmt)
    return None


def asset_size(asset):
    kind = str(asset.get("type"))
    extra = asset.get("extra", [])
    if kind in BPP:
        if len(extra) >= 2 and isinstance(extra[0], int) and isinstance(extra[1], int):
            return extra[0] * extra[1] * BPP[kind] // 8
        return None
    return None


def parse_ld_segment_symbols(path):
    """Ordered `_<name>SegmentRomStart` assignments from the decomp linker script.

    The script is generated from the same Splat metadata as the yaml, so its
    order is the ROM order. The symbol spelling (for example
    `_lang_lang1_dat_rnc`) is authoritative; deriving it from the yaml path
    would be a guess.
    """
    names = []
    if not os.path.exists(path):
        return names
    pattern = re.compile(r"^\s*_([A-Za-z0-9_]+)SegmentRomStart\s*=\s*__romPos\s*;")
    with open(path, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            match = pattern.match(line)
            if match:
                names.append(match.group(1))
    return names


IMG_SYMBOL = re.compile(r"^\s*(img_[A-Za-z0-9_]+)\s*=\s*\.\s*;\s*$")
IMG_OBJECT = re.compile(
    r"^\s*build/assets/(.+)\.(rgba16|rgba32|i4|i8|ia16|ci4|ci8|pal)(\.rnc)?(\.png)?\.o\(\.data\*\)\s*;\s*$")
SEGMENT_START = re.compile(r"^\s*_([A-Za-z0-9_]+)SegmentRomStart\s*=\s*__romPos\s*;")


def parse_ld_image_symbols(path):
    """[(symbol, asset_path, format, is_rnc, segment_index)] in linker order.

    Splat's asset symbol names are not derivable from the yaml path alone (a
    `D_...` suffix is duplicated for some level textures), so the linker script
    is the authority. It also tells which top-level segment owns the object.
    """
    records = []
    if not os.path.exists(path):
        return records
    segment_index = -1
    pending = None
    with open(path, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            if SEGMENT_START.match(line):
                segment_index += 1
                pending = None
                continue
            match = IMG_SYMBOL.match(line)
            if match:
                pending = [match.group(1), None, None, False, segment_index]
                records.append(pending)
                continue
            if pending is not None and pending[1] is None:
                object_match = IMG_OBJECT.match(line)
                if object_match:
                    pending[1] = object_match.group(1)
                    pending[2] = object_match.group(2)
                    pending[3] = object_match.group(3) is not None
                continue
    ensure(records, "linker script defines no image symbols")
    return [tuple(r) for r in records]


def scan_source_image_symbols(src_root):
    """Every `img_...` identifier referenced by the pinned game sources."""
    needed = set()
    pattern = re.compile(r"\b(img_[A-Za-z0-9_]+)")
    for base, _, files in os.walk(src_root):
        for name in files:
            if not name.endswith(".c"):
                continue
            path = os.path.join(base, name)
            with open(path, encoding="utf-8", errors="replace") as handle:
                needed.update(pattern.findall(handle.read()))
    return needed


def parse_symbol_addrs(path):
    symbols = {}
    if not os.path.exists(path):
        return symbols
    with open(path, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            match = re.match(r"\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+)", line)
            if match:
                symbols[match.group(1)] = int(match.group(2), 16)
    return symbols


def link_log_symbols(path):
    if not path or not os.path.exists(path):
        return None
    needed = set()
    with open(path, encoding="utf-8", errors="replace") as handle:
        for line in handle:
            match = re.search(r"undefined reference to `([^']+)'", line)
            if match:
                needed.add(match.group(1))
    return needed


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", required=True)
    parser.add_argument("--rom", required=True)
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--expected-xxh3", default="")
    parser.add_argument("--expected-sha256", default="")
    parser.add_argument("--link-log", default="")
    parser.add_argument("--all-images", action="store_true",
                        help="generate every non-palette, non-mipmap image the linker script names")
    parser.add_argument("--overlay2-linked", action="store_true",
                        help="include the single whitelisted ON-only overlay-2 binary mipmap asset")
    args = parser.parse_args()

    yaml_path = os.path.join(args.sssv, "sssv.us.yaml")
    ld_path = os.path.join(args.sssv, "sssv.us.ld")
    ensure(os.path.exists(yaml_path), "missing " + yaml_path)
    ensure(os.path.exists(args.rom), "missing ROM " + args.rom)

    with open(args.rom, "rb") as handle:
        rom = handle.read()
    ensure(len(rom) == 0x800000, "ROM is %d bytes, expected 8388608" % len(rom))
    ensure(rom[0:4] == b"\x80\x37\x12\x40",
           "ROM is not a big-endian .z64 image (first bytes %s)" % rom[0:4].hex())
    name = rom[0x20:0x34].rstrip(b"\x00").decode("ascii", "replace")
    country = chr(rom[0x3E])
    crc1 = int.from_bytes(rom[0x10:0x14], "big")
    crc2 = int.from_bytes(rom[0x14:0x18], "big")
    rom_sha = hashlib.sha256(rom).hexdigest().upper()
    if args.expected_sha256:
        ensure(rom_sha == args.expected_sha256.upper(),
               "ROM SHA-256 is %s, expected %s (wrong or modified image)" %
               (rom_sha, args.expected_sha256.upper()))

    top, assets = flatten(parse_yaml(yaml_path))
    ensure(len(top) > 100, "implausible segment count: %d" % len(top))

    # Segment ranges: several named sections share one ROM offset (they are
    # RAM-only placeholders whose objects contribute no file bytes, e.g. the
    # framebuffer and the linked segment buffers). Only the last entry at an
    # offset owns the span up to the next distinct offset; the others are
    # zero-length, exactly as `__romPos += SIZEOF(.x)` computes in the original
    # linker script.
    distinct = []
    for segment in top:
        if not distinct or distinct[-1] != segment["start"]:
            distinct.append(segment["start"])
    next_distinct = {}
    for index, start in enumerate(distinct):
        next_distinct[start] = distinct[index + 1] if index + 1 < len(distinct) else len(rom)
    group_last = {}
    for index, segment in enumerate(top):
        same = (index + 1 == len(top)) or (top[index + 1]["start"] != segment["start"])
        segment["end"] = next_distinct[segment["start"]] if same else segment["start"]
        ensure(segment["start"] <= segment["end"],
               "segment %s has a reversed range" % segment.get("name"))
        ensure(segment["end"] <= len(rom),
               "segment %s ends past the ROM" % segment.get("name"))
        segment["size"] = segment["end"] - segment["start"]

    published = parse_symbol_addrs(os.path.join(args.sssv, "symbol_addrs.us.txt"))
    ld_names = parse_ld_segment_symbols(ld_path)
    ensure(len(ld_names) == len(top),
           "linker script defines %d ROM segments, yaml has %d" % (len(ld_names), len(top)))
    ensure(len(set(ld_names)) == len(ld_names), "duplicate segment symbol in the linker script")
    mismatches = []
    checked = 0
    for segment, symbol_name in zip(top, ld_names):
        segment["symbol"] = symbol_name
        for suffix, value in (("Start", segment["start"]), ("End", segment["end"])):
            symbol = "_%sSegmentRom%s" % (symbol_name, suffix)
            if symbol in published:
                checked += 1
                if published[symbol] != value:
                    mismatches.append((symbol, value, published[symbol]))
    ensure(not mismatches,
           "published segment values disagree with the yaml: %s" % mismatches[:6])

    # Asset table. The end offset is the next asset start, which is how Splat
    # lays the subsegments out; it lets the image generator verify that a raw
    # asset's declared dimensions exactly cover the gap.
    for index, asset in enumerate(assets):
        next_start = assets[index + 1]["start"] if index + 1 < len(assets) else asset["parent"]["end"]
        end = min(next_start, asset["parent"]["end"])
        if end < asset["start"]:
            end = asset["start"]
        asset["end"] = end
        ensure(asset["end"] <= len(rom), "asset at 0x%X ends past the ROM" % asset["start"])
        asset["declared_size"] = asset_size(asset)

    image_assets = []
    ld_images = {r[0]: r for r in parse_ld_image_symbols(ld_path)}
    candidates = [
        a for a in assets
        if isinstance(a.get("path"), str) and a["path"].startswith("img/")
        and (str(a.get("type")) in BPP or str(a.get("type")) == "rnc"
             or str(a.get("type")) == "palette")
    ]
    by_object = {}
    for asset in candidates:
        kind = str(asset.get("type"))
        if kind == "rnc":
            extra = asset.get("extra", [])
            if not extra or extra[0] not in BPP:
                continue
            key = (asset["path"], extra[0], True)
        elif kind == "palette":
            key = (asset["path"], "pal", False)
        else:
            key = (asset["path"], kind, False)
        ensure(key not in by_object, "duplicate image object %s" % (key,))
        by_object[key] = asset

    required = None
    needed = link_log_symbols(args.link_log)
    if needed:
        required = {s for s in needed if s.startswith("img_")}
    if args.all_images:
        required = {
            symbol for symbol, record in ld_images.items()
            if record[1] is not None and (record[1], record[2], record[3]) in by_object
        }
    if not required:
        required = scan_source_image_symbols(os.path.join(args.sssv, "src.us"))
    required = {s for s in required if s in ld_images}
    ensure(required, "no referenced image symbol is defined by the linker script")
    missing_ld = sorted(s for s in required if s not in ld_images)
    ensure(not missing_ld, "referenced images missing from the linker script: %s" % missing_ld[:8])
    missing_yaml = []
    for symbol in sorted(required):
        _, object_path, format_, is_rnc, _ = ld_images[symbol]
        asset = by_object.get((object_path, format_, is_rnc))
        if asset is None:
            missing_yaml.append((symbol, object_path, format_, is_rnc))
            continue
        ensure("image_symbol" not in asset, "image asset %s paired twice" % object_path)
        asset["image_symbol"] = symbol
        image_assets.append(asset)
    ensure(not missing_yaml,
           "referenced images missing from the yaml: %s" % missing_yaml[:8])

    binary_asset = None
    if args.overlay2_linked:
        # One explicitly verified ON-only binary mipmap interval: the YAML
        # entry [0x41D70, bin, D_010084A0_41D70] up to the next boundary.
        bin_entries = [
            a for a in assets
            if isinstance(a.get("start"), int) and a["start"] == 0x41D70
            and str(a.get("type")) == "bin"
            and a.get("path") == "D_010084A0_41D70"
        ]
        ensure(len(bin_entries) == 1,
               "overlay-2 bin asset [0x41D70, bin, D_010084A0_41D70] not found uniquely")
        binary_asset = bin_entries[0]
        ensure(binary_asset["end"] == 0x43DA0,
               "overlay-2 bin asset end 0x%X != 0x43DA0" % binary_asset["end"])
        parent = binary_asset["parent"]
        ensure(parent.get("vram") == 0x01000000 and parent.get("start") == 0x398D0,
               "overlay-2 bin parent segment metadata drifted")
        vma = parent["vram"] + (binary_asset["start"] - parent["start"])
        ensure(vma == 0x010084A0,
               "overlay-2 bin computed VMA 0x%X != 0x010084A0" % vma)
        binary_symbol = "D_010084A0_41D70_bin"
        ensure(binary_symbol in published,
               "overlay-2 bin symbol %s missing from symbol_addrs" % binary_symbol)
        ensure(published[binary_symbol] == vma,
               "overlay-2 bin symbol %s value 0x%X != computed VMA 0x%X" %
               (binary_symbol, published[binary_symbol], vma))
        with open(ld_path, encoding="utf-8", errors="replace") as handle:
            ld_text = handle.read()
        ensure(re.search(r"(?m)^\s*%s\s*=\s*\.\s*;\s*$" % re.escape(binary_symbol), ld_text) is not None,
               "overlay-2 bin symbol missing from linker script")
        ensure(re.search(r"(?m)^\s*build/assets/D_010084A0_41D70\.bin\.o\(\.data\*\)\s*;\s*$",
                         ld_text) is not None,
               "overlay-2 bin object missing from linker script")
        binary_asset["image_symbol"] = binary_symbol
        binary_asset["declared_size"] = binary_asset["end"] - binary_asset["start"]
        image_assets.append(binary_asset)

    for asset in image_assets:
        if str(asset.get("type")) == "bin":
            ensure(asset is binary_asset, "unexpected non-whitelisted binary asset")
            continue
        if str(asset.get("type")) == "palette":
            # A TLUT is stored as raw big-endian RGBA16 entries. The linker
            # object covers the whole padded gap; that is the exact byte count
            # the game copies.
            asset["declared_size"] = asset["end"] - asset["start"]
            continue
        if str(asset.get("type")) != "rnc":
            ensure(asset["declared_size"] is not None,
                   "%s has no declared dimensions" % asset["path"])
            ensure(asset["declared_size"] <= asset["end"] - asset["start"],
                   "%s declares %d bytes but the ROM gap is %d" %
                   (asset["path"], asset["declared_size"], asset["end"] - asset["start"]))
    by_symbol = {}
    for asset in image_assets:
        ensure(asset["image_symbol"] not in by_symbol,
               "duplicate image symbol %s" % asset["image_symbol"])
        by_symbol[asset["image_symbol"]] = asset

    # Optional link-log check: every *_SegmentRomStart/End the link needs must
    # be produced here.
    needed = link_log_symbols(args.link_log)
    missing = []
    if needed:
        produced = set()
        for segment in top:
            produced.add("_%sSegmentRomStart" % segment["symbol"])
            produced.add("_%sSegmentRomEnd" % segment["symbol"])
        for symbol in needed:
            if re.match(r"^_[A-Za-z0-9_]+SegmentRom(Start|End)$", symbol) and symbol not in produced:
                missing.append(symbol)
    ensure(not missing, "link log needs segments the yaml does not define: %s" % missing[:8])

    out_dir = os.path.abspath(args.out_dir)
    os.makedirs(out_dir, exist_ok=True)

    lines = [
        "/* Generated by gen_rom_segments.py. Do not edit.",
        " *",
        " * Absolute ROM offsets. In the original build these are linker values,",
        " * not C objects; the game declares them as `extern Addr` (u8[]) and uses",
        " * the value as a cartridge byte offset. On an AArch64 PIE a .set absolute",
        " * symbol is the only spelling that preserves that meaning.",
        " */",
    ]
    for segment in top:
        for suffix, value in (("Start", segment["start"]), ("End", segment["end"])):
            symbol = "_%sSegmentRom%s" % (segment["symbol"], suffix)
            lines.append("    .globl %s" % symbol)
            lines.append("    .type %s, %%object" % symbol)
            lines.append("    .set %s, 0x%X" % (symbol, value))
    lines.append("")
    asm_path = os.path.join(out_dir, "sssvnx_rom_segments.s")
    with open(asm_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines))

    header = [
        "/* Generated by gen_rom_segments.py. Do not edit. */",
        "#pragma once",
        "#define SSSVNX_ROM_EXPECTED_SIZE 0x%Xu" % len(rom),
        "#define SSSVNX_ROM_EXPECTED_CRC1 0x%08Xu" % crc1,
        "#define SSSVNX_ROM_EXPECTED_CRC2 0x%08Xu" % crc2,
        "#define SSSVNX_ROM_IMAGE_NAME \"%s\"" % name.replace('"', ""),
        "#define SSSVNX_ROM_COUNTRY_CODE '%s'" % country,
        "#define SSSVNX_ROM_EXPECTED_XXH3_64 \"%s\"" % args.expected_xxh3.upper(),
        "#define SSSVNX_ROM_EXPECTED_SHA256 \"%s\"" % rom_sha,
        "",
    ]
    header_path = os.path.join(out_dir, "sssvnx_rom_expected.h")
    with open(header_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(header))

    table = {
        "rom": {
            "path": os.path.abspath(args.rom),
            "size": len(rom),
            "sha256": rom_sha,
            "xxh3_64": args.expected_xxh3.upper(),
            "image_name": name,
            "country_code": country,
            "crc1": "0x%08X" % crc1,
            "crc2": "0x%08X" % crc2,
        },
        "checked_published_symbols": checked,
        "segments": [
            {
                "name": s.get("name"),
                "symbol": s["symbol"],
                "type": str(s.get("type")),
                "start": s["start"],
                "end": s["end"],
                "vram": s.get("vram") if isinstance(s.get("vram"), int) else None,
            }
            for s in top
        ],
        "assets": [
            {
                "start": a["start"],
                "end": a["end"],
                "type": str(a.get("type")),
                "path": a.get("path"),
                "extra": a.get("extra", []),
                "image_symbol": a.get("image_symbol"),
                "declared_size": a.get("declared_size"),
                "segment": a["parent"].get("name"),
                "segment_start": a["parent"]["start"],
                "segment_vram": a["parent"].get("vram") if isinstance(a["parent"].get("vram"), int) else None,
            }
            for a in assets
            if a.get("image_symbol")
        ],
    }
    table_path = os.path.join(out_dir, "rom_assets.json")
    with open(table_path, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(table, handle, indent=2, sort_keys=True)
        handle.write("\n")

    print("SSSV_NATIVE_ROM_SEGMENTS segments=%d assets=%d images=%d published_checked=%d "
          "rom=%d sha256=%s" %
          (len(top), len(assets), len(image_assets), checked, len(rom), rom_sha[:16]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
