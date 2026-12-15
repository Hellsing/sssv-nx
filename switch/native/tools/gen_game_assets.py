#!/usr/bin/env python3
"""Materialize the game's image assets for the native SSSV source route.

Inputs:
  * `rom_assets.json` from `gen_rom_segments.py` (authoritative symbol names,
    ROM offsets, formats and declared dimensions), and
  * the verified US 1.0 ROM.

Two kinds of asset are handled, matching how the original build produced them:

  raw   (`rgba16`, `i8`, `i4`, ...)  the decomp runs `tools/image_converter.py`
        over the checked-in PNG. The result must be byte-identical to the ROM
        slice at the asset's offset; that equality is asserted here, so the
        native arrays are the same bytes the original cartridge contained.

  rnc   (`rgba16.rnc`, ...)  the cartridge holds a Rob Northen compressed
        stream that the game decompresses at runtime. The stream is sliced from
        the ROM and its header is validated against the declared format and
        dimensions (offset 4 uncompressed size, offset 8 compressed size).

The generated assembler defines each `img_*` symbol as a real byte array (the
game declares them `extern Addr`, i.e. u8[]) with 16-byte alignment, and a C
table registers each array's original N64 virtual address so `SEGMENT_OFFSET`
and display-list tokens resolve to the same offsets as the original image.

Nothing is written outside `--out-dir`.
"""

import argparse
import hashlib
import json
import os
import struct
import subprocess
import sys

BPP = {"rgba16": 16, "rgba32": 32, "i4": 4, "i8": 8, "ia16": 16, "ci4": 4, "ci8": 8}


def ensure(condition, message):
    if not condition:
        raise SystemExit("gen_game_assets: " + message)


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest().upper()


def convert_raw(python, converter, fmt, png_path, out_path):
    proc = subprocess.run([python, converter, fmt, png_path, out_path],
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    ensure(proc.returncode == 0,
           "image_converter failed for %s: %s" % (png_path, proc.stderr.decode("utf-8", "replace")))
    with open(out_path, "rb") as handle:
        return handle.read()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--table", required=True, help="rom_assets.json")
    parser.add_argument("--rom", required=True)
    parser.add_argument("--sssv", required=True, help="pinned mkst/sssv checkout")
    parser.add_argument("--out-dir", required=True)
    parser.add_argument("--python", required=True, help="python with pypng for image_converter")
    parser.add_argument("--manifest", default="")
    args = parser.parse_args()

    with open(args.table, encoding="utf-8") as handle:
        table = json.load(handle)
    with open(args.rom, "rb") as handle:
        rom = handle.read()
    ensure(len(rom) == 0x800000, "ROM size mismatch")

    converter = os.path.join(args.sssv, "tools", "image_converter.py")
    ensure(os.path.exists(converter), "missing image_converter.py")

    out_dir = os.path.abspath(args.out_dir)
    bins_dir = os.path.join(out_dir, "bin")
    os.makedirs(bins_dir, exist_ok=True)

    records = []
    raw_count = 0
    rnc_count = 0
    palette_count = 0
    bin_count = 0
    for asset in table["assets"]:
        symbol = asset["image_symbol"]
        start = asset["start"]
        end = asset["end"]
        fmt = asset["type"]
        extra = asset.get("extra") or []
        if fmt == "bin":
            # Only the verified ON-only overlay-2 mipmap interval is allowed;
            # never blanket-include arbitrary binary ranges or duplicates.
            ensure(bin_count == 0, "%s: duplicate binary asset entry refused" % symbol)
            ensure(symbol == "D_010084A0_41D70_bin" and
                   asset.get("path") == "D_010084A0_41D70",
                   "%s: non-whitelisted binary asset refused" % symbol)
            ensure(start == 0x41D70 and end == 0x43DA0,
                   "%s: binary interval [0x%X,0x%X) drifted from [0x41D70,0x43DA0)" %
                   (symbol, start, end))
            length = end - start
            ensure(length == 0x2030,
                   "%s: unexpected binary length 0x%X" % (symbol, length))
            data = rom[start:end]
            ensure(len(data) == length, "%s: ROM slice is truncated" % symbol)
            kind = "bin"
            bin_count += 1
            detail = {"bytes": length}
        elif fmt == "palette":
            length = end - start
            ensure(length > 0 and length % 2 == 0 and length <= 2048,
                   "%s: implausible TLUT length %d" % (symbol, length))
            data = rom[start:start + length]
            kind = "palette"
            palette_count += 1
            detail = {"bytes": length, "entries": length // 2}
        elif fmt == "rnc":
            fmt = extra[0]
            header = rom[start:start + 18]
            ensure(header[0:3] == b"RNC", "%s: missing RNC signature" % symbol)
            method = header[3]
            ensure(method in (1, 2), "%s: unexpected RNC method %d" % (symbol, method))
            uncompressed, compressed = struct.unpack(">II", header[4:12])
            ensure(compressed > 0 and start + 18 + compressed <= end,
                   "%s: compressed length %d does not fit the ROM range %d" %
                   (symbol, compressed, end - start))
            if len(extra) >= 3 and isinstance(extra[1], int) and isinstance(extra[2], int):
                expected = extra[1] * extra[2] * BPP[fmt] // 8
                ensure(uncompressed == expected,
                       "%s: header says %d decoded bytes, %dx%d %s is %d" %
                       (symbol, uncompressed, extra[1], extra[2], fmt, expected))
            data = rom[start:start + 18 + compressed]
            kind = "rnc"
            rnc_count += 1
            detail = {"method": method, "uncompressed": uncompressed, "compressed": compressed}
        else:
            ensure(fmt in BPP, "%s: unsupported image format %s" % (symbol, fmt))
            length = asset["declared_size"]
            ensure(length is not None, "%s: no declared dimensions" % symbol)
            ensure(start + length <= end, "%s: %d bytes do not fit the ROM gap %d" %
                   (symbol, length, end - start))
            png = os.path.join(args.sssv, "assets", asset["path"] + "." + fmt + ".png")
            ensure(os.path.exists(png), "%s: missing source PNG %s" % (symbol, png))
            converted = convert_raw(args.python, converter, fmt, png, os.path.join(bins_dir, symbol + ".tmp"))
            os.remove(os.path.join(bins_dir, symbol + ".tmp"))
            ensure(len(converted) == length,
                   "%s: converter produced %d bytes, declared %d" % (symbol, len(converted), length))
            original = rom[start:start + length]
            ensure(converted == original,
                   "%s: converted bytes differ from the ROM slice; byte order or format is wrong" % symbol)
            data = converted
            kind = "raw"
            raw_count += 1
            detail = {"bytes": length}
        blob_path = os.path.join(bins_dir, symbol + ".bin")
        with open(blob_path, "wb") as handle:
            handle.write(data)
        vma = None
        if isinstance(asset.get("segment_vram"), int) and asset["segment_vram"]:
            vma = asset["segment_vram"] + (start - asset["segment_start"])
        records.append({
            "symbol": symbol,
            "kind": kind,
            "format": fmt,
            "rom_start": start,
            "rom_end": start + len(data),
            "bytes": len(data),
            "sha256": sha256_bytes(data),
            "blob": blob_path,
            "vma": vma,
            "detail": detail,
        })

    asm = [
        "/* Generated by gen_game_assets.py. Do not edit.",
        " * Each img_* symbol is a real byte array; the game declares it",
        " * `extern Addr` (u8[]). 16-byte alignment keeps the N64 texture/CI",
        " * alignment the original linker provided.",
        " */",
        "    .section .rodata.sssvnx_assets,\"a\",%progbits",
    ]
    for record in records:
        asm.append("    .balign 16")
        asm.append("    .globl %s" % record["symbol"])
        asm.append("    .type %s, %%object" % record["symbol"])
        asm.append("%s:" % record["symbol"])
        asm.append("    .incbin \"%s\"" % record["blob"].replace("\\", "/"))
        asm.append("    .size %s, . - %s" % (record["symbol"], record["symbol"]))
    asm.append("")
    asm_path = os.path.join(out_dir, "sssvnx_game_assets.s")
    with open(asm_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(asm))

    c_lines = [
        "/* Generated by gen_game_assets.py. Do not edit. */",
        "#include <stdint.h>",
        "#include \"sssvnx_gfx_token.h\"",
        "",
    ]
    for record in records:
        c_lines.append("extern unsigned char %s[];" % record["symbol"])
    c_lines.append("")
    c_lines.append("void sssvnx_register_asset_symbols(void) {")
    for record in records:
        if record["vma"] is None:
            continue
        c_lines.append("    sssvnx_gfx_register_symbol_host((uintptr_t)%s, 0x%08XU);" %
                       (record["symbol"], record["vma"]))
    c_lines.append("}")
    c_lines.append("")
    c_path = os.path.join(out_dir, "sssvnx_asset_symbols.c")
    with open(c_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(c_lines))

    manifest = {
        "assets": records,
        "raw_count": raw_count,
        "rnc_count": rnc_count,
        "palette_count": palette_count,
        "bin_count": bin_count,
        "total_bytes": sum(r["bytes"] for r in records),
    }
    manifest_path = args.manifest or os.path.join(out_dir, "assets.json")
    with open(manifest_path, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(manifest, handle, indent=2, sort_keys=True)
        handle.write("\n")

    if bin_count:
        print("SSSV_NATIVE_ASSETS raw=%d rnc=%d palette=%d bytes=%d bin=%d" %
              (raw_count, rnc_count, palette_count, manifest["total_bytes"], bin_count))
    else:
        print("SSSV_NATIVE_ASSETS raw=%d rnc=%d palette=%d bytes=%d" %
              (raw_count, rnc_count, palette_count, manifest["total_bytes"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
