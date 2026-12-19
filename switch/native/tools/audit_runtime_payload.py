#!/usr/bin/env python3
"""Audit the native SSSV artifact for embedded game payloads.

The runtime-asset migration keeps every original game data byte out of the
NRO/ELF: data/image/typed/Dan/standalone/glyph units are payload-free BSS
skeletons, and a validated local O2R archive is populated from the player's
verified ROM at startup.  This tool checks:

  * generated skeleton C/asm sources contain no data initializers or .incbin;
  * generated object files are valid ELF objects with no file-backed alloc
    data sections (the one 128-byte pointer table in sssvnx_runtime_data is
    zero/relocation-only metadata; descriptor/recipe tables are bounded
    metadata);
  * the link map contains no compiled src.us/data payload objects and no
    .incbin asset assembly;
  * distinctive decoded and raw slices from the verified ROM do not appear in
    the NRO, ELF or generated object data sections (a supplied
    legacy/positive-control artifact must hit).

Legal distribution clearance is a separate owner/licensing decision and is not
asserted by this technical payload audit.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import struct
import sys

K_RAW8, K_BE16, K_VTX, K_GFX, K_RIGKEYFRAME, K_DEMOINPUT = 1, 2, 3, 4, 5, 6
K_IMAGE_RAW, K_IMAGE_RNC, K_IMAGE_BIN, K_ZERO, K_TYPED = 7, 8, 9, 10, 11
K_OBJECTDATA, K_RIGANIM, K_IMAGE_GLYPH = 12, 13, 14

OVERLAY_FILES = (
    "sssvnx_gorilla_data.c",
    "sssvnx_pose_707310.c", "sssvnx_pose_rabbit.c", "sssvnx_pose_kangaroo.c",
    "sssvnx_pose_polar_bear.c", "sssvnx_pose_scorpion.c", "sssvnx_pose_evo.c",
    "sssvnx_pose_vulture.c", "sssvnx_pose_walrus.c",
    "sssvnx_independent_polar_bear.c", "sssvnx_independent_707310.c",
    "sssvnx_independent_scorpion_a.c", "sssvnx_independent_scorpion_b.c",
    "sssvnx_independent_evo.c", "sssvnx_independent_716900.c",
    "sssvnx_independent_716900_data.c", "sssvnx_independent_716900_cont.c",
    "sssvnx_independent_7B7C80.c", "sssvnx_independent_725D10.c",
    "sssvnx_independent_2CB20.c", "sssvnx_particle_data.c",
)

BASE_OBJECT_NAMES = {
    "sssvnx_runtime_data.c.obj",
    "sssvnx_game_assets.c.obj",
    "sssvnx_asset_table.c.obj",
    "sssvnx_glyph_widths.c.obj",
}
OVERLAY_OBJECT_NAMES = {
    "sssvnx_dan_data.c.obj",
    "sssvnx_dan_ram.s.obj",
    "sssvnx_standalone_data_7C6F90.c.obj",
    "sssvnx_terminal_data_7C79C0.c.obj",
} | {name + ".obj" for name in OVERLAY_FILES}
REQUIRED_OBJECT_NAMES = BASE_OBJECT_NAMES | OVERLAY_OBJECT_NAMES


def required_object_names(overlay2: bool = True):
    return BASE_OBJECT_NAMES | (OVERLAY_OBJECT_NAMES if overlay2 else set())

ASM_DATA_DIRECTIVES = (
    ".incbin", ".byte", ".short", ".word", ".long", ".quad", ".8byte",
    ".ascii", ".asciz", ".string", ".2byte", ".4byte", ".8byte",
)
PLAIN_ASM_ALLOWED = {
    ".section", ".balign", ".p2align", ".globl", ".global", ".type",
    ".size", ".zero", ".set", ".space", ".skip",
}


def skeleton_paths(stage: pathlib.Path, overlay2: bool = True):
    src = stage / "src"
    files = [src / "sssvnx_runtime_data.c",
             stage / "assets" / "sssvnx_game_assets.c",
             src / "sssvnx_glyph_widths.c"]
    if overlay2:
        files += [src / "sssvnx_dan_data.c",
                  src / "sssvnx_dan_ram.s",
                  src / "sssvnx_standalone_data_7C6F90.c",
                  src / "sssvnx_terminal_data_7C79C0.c"]
        files += [src / name for name in OVERLAY_FILES]
    return files


def _strip_c_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def _check_c_inline_asm(text: str) -> list[str]:
    errors = []
    for m in re.finditer(r"(?:__asm__|__asm|asm)\s*\(", text):
        start = m.end()
        depth = 1
        i = start
        while i < len(text) and depth:
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
            i += 1
        body = text[start:i - 1]
        if depth != 0:
            errors.append("unterminated inline assembly")
            continue
        for lit in re.findall(r'"((?:\\.|[^"\\])*)"', body):
            content = lit.encode("utf-8").decode("unicode_escape", "replace")
            if ".incbin" in content:
                errors.append("inline assembly contains .incbin")
            for directive in ASM_DATA_DIRECTIVES:
                if directive == ".incbin":
                    continue
                if re.search(r"(?:^|\s)" + re.escape(directive) + r"(?:\s|$)",
                             content):
                    errors.append(
                        f"inline assembly contains data directive {directive}")
    return errors


def _check_plain_asm(name: str, text: str) -> list[str]:
    errors = []
    for lineno, raw in enumerate(text.splitlines(), 1):
        line = re.sub(r"/\*.*?\*/", "", raw)
        line = re.sub(r"//.*$", "", line)
        stripped = line.strip()
        if not stripped:
            continue
        if re.fullmatch(r"[A-Za-z_.$][A-Za-z0-9_.$]*:\s*", stripped):
            continue
        if re.match(r"^[A-Za-z_.$][A-Za-z0-9_.$]*:\s+", stripped):
            errors.append(f"{name}:{lineno}: label with inline data/content")
            continue
        token = stripped.split()[0]
        if ".incbin" in stripped:
            errors.append(f"{name}:{lineno}: .incbin directive present")
            continue
        if token in ASM_DATA_DIRECTIVES:
            errors.append(f"{name}:{lineno}: asm data directive {token} present")
            continue
        if token not in PLAIN_ASM_ALLOWED:
            errors.append(f"{name}:{lineno}: unexpected assembly directive/content {token}")
            continue
        if token in (".zero", ".space", ".skip"):
            args = stripped[len(token):].strip().split(",")[0].strip()
            if not re.fullmatch(r"(?:0[xX][0-9A-Fa-f]+|\d+)", args):
                errors.append(f"{name}:{lineno}: non-constant {token} size")
    return errors


def check_skeleton_text(name: str, text: str) -> list[str]:
    errors: list[str] = []
    if ".incbin" in text:
        errors.append(f"{name}: .incbin directive present")
    if name.lower().endswith(".s") or name.lower().endswith(".asm"):
        return errors + _check_plain_asm(name, text)

    errors.extend(_check_c_inline_asm(text))
    clean = _strip_c_comments(text)
    # Blank inline assembly spans (validated separately above) so their string
    # literals are not mistaken for C initializers.
    clean_list = list(clean)
    for m in re.finditer(r"(?:__asm__|__asm|asm)\s*\(", clean):
        if clean_list[m.start()] == " ":
            continue
        start = m.end() - 1
        depth = 0
        i = start
        while i < len(clean):
            if clean[i] == "(":
                depth += 1
            elif clean[i] == ")":
                depth -= 1
                if depth == 0:
                    i += 1
                    break
            i += 1
        for j in range(m.start(), min(i, len(clean_list))):
            if clean_list[j] != "\n":
                clean_list[j] = " "
    clean = "".join(clean_list)
    # Drop preprocessor lines (includes/guards/macros); generated skeletons
    # never place payload bytes in a macro.
    clean = "\n".join(line for line in clean.splitlines()
                      if not line.lstrip().startswith("#"))
    # Remove only verified pointer-table initializers (symbol relocations).
    body = list(clean)
    pos = 0
    while True:
        m = re.search(
            r"(?m)^[ \t]*s16[ \t]*\*[ \t]*[A-Za-z_]\w*[ \t]*"
            r"\[[ \t]*\d*[ \t]*\][ \t]*=[ \t]*\{", clean[pos:])
        if not m:
            break
        brace = pos + m.end() - 1
        depth = 0
        end = -1
        for i in range(brace, len(clean)):
            if clean[i] == "{":
                depth += 1
            elif clean[i] == "}":
                depth -= 1
                if depth == 0:
                    end = i
                    break
        if end < 0:
            errors.append(f"{name}: unterminated initializer")
            break
        inner = clean[brace + 1:end]
        residue = re.sub(r"[A-Za-z_]\w*|[\s,]", "", inner)
        if residue:
            errors.append(
                f"{name}: pointer table contains non-symbol tokens: {residue[:24]!r}")
        for i in range(pos + m.start(), end + 1):
            body[i] = " "
        pos = end + 1
    remainder = "".join(body)
    # Any remaining assignment initializer (scalar/string/array) is payload.
    for m in re.finditer(r"(?<![=!<>])=(?!=)", remainder):
        line_start = remainder.rfind("\n", 0, m.start()) + 1
        line_end = remainder.find("\n", m.start())
        near = remainder[line_start:line_end if line_end >= 0 else len(remainder)].strip()
        errors.append(f"{name}: data initializer present near {near[:48]!r}")
    # Brace initializers without '=' (unusual) are also not allowed.
    if "{" in remainder:
        errors.append(f"{name}: unexpected brace initializer/construct")
    # String literals are only allowed as static-assert diagnostics.
    for m in re.finditer(r'"((?:\\.|[^"\\])*)"', remainder):
        prefix = remainder[max(0, m.start() - 200):m.start()]
        if "_Static_assert" not in prefix and "sizeof" not in prefix:
            errors.append(f"{name}: unexpected string literal in generated skeleton")
    return errors


def check_map_text(text: str) -> list[str]:
    errors = []
    lowered = text.replace("\\", "/")
    if "/src.us/data/" in lowered or "src.us/data/" in lowered:
        errors.append("map: compiled src.us/data payload object is still linked")
    if "sssvnx_game_assets.s" in lowered:
        errors.append("map: .incbin image assembly (sssvnx_game_assets.s) is still linked")
    if "incbin" in lowered:
        errors.append("map: incbin symbol present")
    if "sssvnx_runtime_data.c.obj" not in lowered:
        errors.append("map: runtime data BSS skeleton is missing")
    if "sssvnx_archive.c.obj" not in lowered:
        errors.append("map: runtime archive support is missing")
    if "sssvnx_asset_table.c.obj" not in lowered:
        errors.append("map: runtime asset descriptor table is missing")
    return errors


def elf_sections(data: bytes) -> list[dict]:
    """Parse ELF64 little-endian section headers; raise ValueError if invalid."""
    if len(data) < 64 or data[:4] != b"\x7fELF":
        raise ValueError("not an ELF file")
    if data[4] != 2 or data[5] != 1:
        raise ValueError("not a little-endian ELF64 file")
    e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    if e_shentsize < 64 or e_shnum == 0 or e_shstrndx >= e_shnum:
        raise ValueError("invalid section table metadata")
    if e_shoff > len(data) or e_shnum * e_shentsize > len(data) - e_shoff:
        raise ValueError("section table out of bounds")
    shstr_hdr = e_shoff + e_shstrndx * e_shentsize
    shstr_off, shstr_size = struct.unpack_from("<QQ", data, shstr_hdr + 0x18)
    if shstr_off > len(data) or shstr_size > len(data) - shstr_off:
        raise ValueError("section-name table out of bounds")
    shstr = data[shstr_off:shstr_off + shstr_size]
    sections = []
    for i in range(e_shnum):
        off = e_shoff + i * e_shentsize
        name_off, sh_type, flags, _addr, sh_offset, size = struct.unpack_from(
            "<IIQQQQ", data, off)
        if name_off >= len(shstr):
            raise ValueError("section name offset out of bounds")
        end = shstr.find(b"\0", name_off)
        if end < 0:
            raise ValueError("unterminated section name")
        name = shstr[name_off:end].decode("utf-8", "replace")
        if sh_type == 8:  # SHT_NOBITS
            content = b""
        else:
            if sh_offset > len(data) or size > len(data) - sh_offset:
                raise ValueError(f"section {name} out of bounds")
            content = data[sh_offset:sh_offset + size]
        sections.append({
            "index": i, "name": name, "type": sh_type, "flags": flags,
            "data": content, "size": size,
        })
    return sections


def elf_alloc_data_sections(data: bytes) -> list[tuple[str, str, int]]:
    """Return (section name, type, size) for non-NOBITS alloc data sections."""
    out = []
    for sec in elf_sections(data):
        if not (sec["flags"] & 0x2) or sec["type"] == 8 or sec["size"] == 0:
            continue
        if sec["name"].startswith((".data", ".rodata")):
            kind = ("PROGBITS" if sec["type"] == 1 else str(sec["type"]))
            out.append((sec["name"], kind, sec["size"]))
    return out


def check_generated_object(path: pathlib.Path) -> list[str]:
    errors = []
    try:
        data = path.read_bytes()
        sections = elf_sections(data)
    except (OSError, ValueError) as exc:
        return [f"{path.name}: invalid generated ELF object: {exc}"]
    name = path.name
    data_secs = [s for s in sections
                 if (s["flags"] & 0x2) and s["type"] != 8 and s["size"] > 0
                 and s["name"].startswith((".data", ".rodata"))]
    if "sssvnx_asset_table" in name:
        # Descriptor/recipe/name metadata only: writable relro/rodata is
        # allowed but no plain writable .data payload and total file-backed
        # metadata is bounded.
        forbidden = [s for s in data_secs
                     if s["name"] == ".data" or
                     (s["name"].startswith(".data.") and
                      not s["name"].startswith(".data.rel."))]
        if forbidden:
            errors.append(f"{name}: asset_table has writable data sections "
                          f"{[(s['name'], s['size']) for s in forbidden[:4]]}")
        total = sum(s["size"] for s in data_secs)
        if total > 2 * 1024 * 1024:
            errors.append(f"{name}: asset_table metadata sections exceed bound ({total})")
        return errors
    if "sssvnx_runtime_data" in name:
        allowed = [s for s in data_secs
                   if s["name"].startswith(".data.rel.local.")]
        if len(data_secs) != 1 or len(allowed) != 1:
            errors.append(f"{name}: unexpected runtime_data data sections "
                          f"{[(s['name'], s['size']) for s in data_secs[:4]]}")
            return errors
        sec = allowed[0]
        if sec["size"] != 128 or any(sec["data"]):
            errors.append(f"{name}: runtime_data pointer table must be 128 zero "
                          f"bytes (got size={sec['size']})")
        return errors
    if data_secs:
        errors.append(f"{name}: generated skeleton has file-backed data sections "
                      f"{[(s['name'], s['size']) for s in data_secs[:4]]}")
    return errors


def _le16(v):
    return struct.pack("<H", v & 0xFFFF)


def _le32(v):
    return struct.pack("<I", v & 0xFFFFFFFF)


def _be16(b):
    return (b[0] << 8) | b[1]


def _be32(b):
    return int.from_bytes(b, "big")


def _decode_typed(ek, raw):
    if ek == 1:
        return raw
    if ek in (2, 3):
        return b"".join(_le16(_be16(raw[i:i + 2])) for i in range(0, len(raw), 2))
    if ek in (4, 5):
        return b"".join(_le32(_be32(raw[i:i + 4])) for i in range(0, len(raw), 4))
    if ek == 6:
        out = bytearray()
        for i in range(0, len(raw), 6):
            out += b"".join(_le16(_be16(raw[i + j:i + j + 2])) for j in (0, 2, 4))
        return bytes(out)
    if ek == 7:
        out = bytearray()
        for i in range(0, len(raw), 8):
            c = raw[i:i + 8]
            out += _le32(_be32(c[0:4])) + _le16(_be16(c[4:6])) + b"\0\0"
        return bytes(out)
    if ek == 8:
        out = bytearray()
        for i in range(0, len(raw), 24):
            c = raw[i:i + 24]
            out += (_le16(_be16(c[0:2])) + c[2:4] + _le16(_be16(c[4:6])) +
                    c[6:7] + c[7:11] + c[11:14] + _le16(_be16(c[14:16])) +
                    _le16(_be16(c[16:18])) + c[18:24])
        return bytes(out)
    if ek == 9:
        return b"".join(_le16(_be16(raw[i:i + 2])) for i in range(0, len(raw), 2))
    return b""


def _decode_objectdata_scalars(meta, recipe, rom):
    count = int(recipe["count"])
    off = int(recipe["rom_offset"])
    raw = rom[off:off + count * 0x9C]
    out = bytearray()
    for row in range(min(count, 64)):
        s = raw[row * 0x9C:(row + 1) * 0x9C]
        d = bytearray(0xB8)
        struct.pack_into("<H", d, 0x00, _be16(s[0:2]))
        d[0x02] = s[2]
        d[0x03] = s[3]
        struct.pack_into("<I", d, 0x20, _be32(s[0x10:0x14]))
        d[0x24] = s[0x14]
        d[0x25] = s[0x15]
        struct.pack_into("<H", d, 0x26, _be16(s[0x16:0x18]))
        struct.pack_into("<H", d, 0x30, _be16(s[0x1C:0x1E]))
        struct.pack_into("<H", d, 0x32, _be16(s[0x1E:0x20]))
        for w in range(20):
            struct.pack_into("<I", d, 0x34 + w * 4,
                             _be32(s[0x20 + w * 4:0x24 + w * 4]))
        for dst, src in ((0x84, 0x70), (0x86, 0x72), (0x88, 0x74),
                         (0x8A, 0x76), (0x8C, 0x78), (0x8E, 0x7A),
                         (0x90, 0x7C), (0x92, 0x7E), (0x94, 0x80)):
            struct.pack_into("<H", d, dst, _be16(s[src:src + 2]))
        d[0x96] = s[0x82]
        d[0x97] = s[0x83]
        for dst, src in ((0xA0, 0x88), (0xA1, 0x89), (0xA2, 0x8A),
                         (0xA3, 0x8B), (0xA4, 0x8C), (0xA5, 0x8D)):
            d[dst] = s[src]
        struct.pack_into("<H", d, 0xA6, _be16(s[0x8E:0x90]))
        for dst, src in ((0xA8, 0x90), (0xA9, 0x91), (0xAA, 0x92),
                         (0xAB, 0x93), (0xAC, 0x94), (0xAD, 0x95),
                         (0xAE, 0x96), (0xAF, 0x97), (0xB0, 0x98),
                         (0xB1, 0x99)):
            d[dst] = s[src]
        struct.pack_into("<H", d, 0xB2, _be16(s[0x9A:0x9C]))
        out += d
    return bytes(out)


def _decode_riganim_scalars(meta, recipe, rom):
    off = int(recipe["rom_offset"])
    raw = rom[off:off + 84]
    out = bytearray(8 + 10 * 16)
    struct.pack_into("<H", out, 0, _be16(raw[0:2]))
    for i in range(10):
        struct.pack_into("<H", out, 8 + i * 16 + 8,
                         _be16(raw[4 + i * 8 + 4:4 + i * 8 + 6]))
    return bytes(out)


def raw_descriptor_bytes(d, rom):
    kind = d["kind"]
    off, size = int(d["rom_offset"]), int(d["size"])
    if kind == K_ZERO:
        return b""
    if kind == K_IMAGE_RNC:
        if off + 18 > len(rom):
            return b""
        comp = _be32(rom[off + 8:off + 12])
        end = off + 18 + comp
        return rom[off:min(end, len(rom))]
    return rom[off:min(off + size, len(rom))]


def decoded_descriptor_bytes(d, meta, rom):
    kind = d["kind"]
    off, size = int(d["rom_offset"]), int(d["size"])
    if kind == K_ZERO:
        return b""
    if kind in (K_RAW8, K_IMAGE_RAW, K_IMAGE_BIN, K_IMAGE_GLYPH):
        return rom[off:off + size]
    if kind == K_IMAGE_RNC:
        if off + 18 > len(rom):
            return b""
        comp = _be32(rom[off + 8:off + 12])
        return rom[off:off + 18 + comp]
    if kind in (K_BE16, K_RIGKEYFRAME):
        raw = rom[off:off + size]
        return b"".join(_le16(_be16(raw[i:i + 2])) for i in range(0, len(raw), 2))
    if kind == K_VTX:
        raw = rom[off:off + size]
        out = bytearray()
        for i in range(0, len(raw), 16):
            c = raw[i:i + 16]
            out += b"".join(_le16(_be16(c[j:j + 2]))
                            for j in (0, 2, 4, 6, 8, 10)) + c[12:16]
        return bytes(out)
    if kind == K_GFX:
        raw = rom[off:off + size]
        out = bytearray()
        for i in range(0, len(raw), 8):
            out += _le32(_be32(raw[i:i + 4])) + _le32(_be32(raw[i + 4:i + 8]))
        if (int(d.get("flags", 0)) & 1) and len(out) >= 4:
            struct.pack_into("<I", out, 0, 0x0400144F)
        return bytes(out)
    if kind == K_DEMOINPUT:
        raw = rom[off:off + size]
        out = bytearray()
        for i in range(0, len(raw), 6):
            c = raw[i:i + 6]
            out += _le16(_be16(c[0:2])) + c[2:4] + _le16(_be16(c[4:6]))
        return bytes(out)
    if kind == K_TYPED:
        r = meta["typed_recipes"][int(d["aux"])]
        return _decode_typed(r["elem_kind"],
                             rom[r["rom_offset"]:r["rom_offset"] + r["size"]])
    if kind == K_OBJECTDATA:
        return _decode_objectdata_scalars(
            meta, meta["object_recipes"][int(d["aux"])], rom)
    if kind == K_RIGANIM:
        return _decode_riganim_scalars(
            meta, meta["rig_recipes"][int(d["aux"])], rom)
    return b""


def build_anchors(meta, rom, max_anchors=192):
    descs = meta.get("descriptors", [])
    if not descs:
        return []
    anchors: list[tuple[str, bytes]] = []
    seen: set[bytes] = set()

    def add_anchor(name: str, blob: bytes) -> bool:
        if not blob:
            return False
        starts = [0, len(blob) // 3, (len(blob) - 32) // 2, len(blob) - 32]
        for start in starts:
            if start < 0 or start + 32 > len(blob):
                continue
            chunk = blob[start:start + 32]
            if len(set(chunk)) < 6:
                continue
            if chunk in seen:
                continue
            seen.add(chunk)
            anchors.append((name, chunk))
            return True
        return False

    # Guarantee at least one decoded and one raw anchor per present kind.
    present_kinds = sorted({d["kind"] for d in descs if d["kind"] != K_ZERO})
    for kind in present_kinds:
        for d in descs:
            if d["kind"] != kind:
                continue
            add_anchor(d["name"], decoded_descriptor_bytes(d, meta, rom))
            if len(anchors) < max_anchors:
                add_anchor(d["name"] + "#raw", raw_descriptor_bytes(d, rom))
            break
    step = max(1, len(descs) // max_anchors)
    for i, d in enumerate(descs):
        if len(anchors) >= max_anchors:
            break
        if d["kind"] == K_ZERO or (i % step) != 0:
            continue
        add_anchor(d["name"], decoded_descriptor_bytes(d, meta, rom))
        if len(anchors) < max_anchors:
            add_anchor(d["name"] + "#raw", raw_descriptor_bytes(d, rom))
    return anchors


def scan_blob(blob: bytes, anchors, limit=8):
    hits = []
    for name, chunk in anchors:
        pos = blob.find(chunk)
        if pos >= 0:
            hits.append((name, pos))
            if len(hits) >= limit:
                break
    return hits


def audit(stage: pathlib.Path | None, elf: pathlib.Path | None,
          nro: pathlib.Path | None, map_path: pathlib.Path | None,
          metadata: pathlib.Path | None, rom_path: pathlib.Path | None,
          positive_nro: pathlib.Path | None = None,
          positive_elf: pathlib.Path | None = None,
          object_files: list[pathlib.Path] | None = None,
          object_root: pathlib.Path | None = None,
          require_positive_control: bool = False,
          overlay2: bool = True):
    errors: list[str] = []
    runtime_inputs = (stage, elf, nro, map_path, metadata, rom_path,
                      positive_nro, positive_elf, object_root)
    if any(x is not None for x in runtime_inputs) or object_files:
        for label, path in (("stage", stage), ("elf", elf), ("nro", nro),
                            ("map", map_path), ("metadata", metadata),
                            ("rom", rom_path)):
            if path is None:
                errors.append(f"missing required --{label} input")
    else:
        errors.append("no audit inputs supplied")

    def check_file(label: str, path: pathlib.Path | None, want_dir=False):
        if path is None:
            return False
        if want_dir:
            if not path.is_dir():
                errors.append(f"missing {label} directory: {path}")
                return False
            return True
        if not path.is_file():
            errors.append(f"missing {label}: {path}")
            return False
        return True

    stage_ok = check_file("stage", stage, want_dir=True) if stage is not None else False
    elf_ok = check_file("elf", elf) if elf is not None else False
    nro_ok = check_file("nro", nro) if nro is not None else False
    map_ok = check_file("map", map_path) if map_path is not None else False
    metadata_ok = check_file("metadata", metadata) if metadata is not None else False
    rom_ok = check_file("rom", rom_path) if rom_path is not None else False
    pos_nro_ok = (check_file("positive-control NRO", positive_nro)
                  if positive_nro is not None else False)
    pos_elf_ok = (check_file("positive-control ELF", positive_elf)
                  if positive_elf is not None else False)

    checked_sources = 0
    if stage is not None and stage_ok:
        for path in skeleton_paths(stage, overlay2=overlay2):
            if not path.is_file():
                errors.append(f"missing skeleton source: {path}")
                continue
            checked_sources += 1
            errors.extend(check_skeleton_text(str(path),
                                              path.read_text(encoding="utf-8")))

    objects: list[pathlib.Path] = []
    if object_files:
        for path in object_files:
            if check_file("object", path):
                objects.append(path)
    if object_root is not None:
        if check_file("object-root", object_root, want_dir=True):
            wanted = required_object_names(overlay2)
            found: dict[str, list[pathlib.Path]] = {}
            for path in sorted(object_root.rglob("*.obj")):
                if path.name in wanted:
                    found.setdefault(path.name, []).append(path)
            missing = sorted(wanted - set(found))
            if missing:
                errors.append(f"missing generated object(s) under {object_root}: "
                              + ", ".join(missing[:6])
                              + (" ..." if len(missing) > 6 else ""))
            for name in sorted(found):
                objects.extend(found[name])
    if any(x is not None for x in runtime_inputs) and object_root is None \
            and not object_files:
        errors.append("missing generated object inputs (--object-root or --object)")

    checked_objects = 0
    object_sections: list[tuple[pathlib.Path, list[dict]]] = []
    for path in objects:
        if not path.is_file():
            errors.append(f"missing object: {path}")
            continue
        checked_objects += 1
        errors.extend(check_generated_object(path))
        try:
            object_sections.append((path, elf_sections(path.read_bytes())))
        except (OSError, ValueError):
            pass

    if map_path is not None and map_ok:
        errors.extend(check_map_text(
            map_path.read_text(encoding="utf-8", errors="replace")))

    anchors: list[tuple[str, bytes]] = []
    nro_hits = []
    elf_hits = []
    object_hits = 0
    pos_hits = 0
    if require_positive_control and positive_nro is None and positive_elf is None:
        errors.append("at least one positive-control artifact is required")

    meta = None
    rom = None
    if metadata is not None and rom_path is not None and metadata_ok and rom_ok:
        try:
            meta = json.loads(metadata.read_text(encoding="utf-8"))
            rom = rom_path.read_bytes()
            anchors = build_anchors(meta, rom)
        except (OSError, ValueError, KeyError, struct.error) as exc:
            errors.append(f"anchor generation failed: {exc}")
        if not anchors:
            errors.append("anchor generation produced no ROM payload anchors")

    if anchors:
        if nro is not None and nro_ok:
            nro_hits = scan_blob(nro.read_bytes(), anchors)
            if nro_hits:
                errors.append(f"NRO embeds ROM payload anchors: {nro_hits[:3]}")
        if elf is not None and elf_ok:
            elf_hits = scan_blob(elf.read_bytes(), anchors)
            if elf_hits:
                errors.append(f"ELF embeds ROM payload anchors: {elf_hits[:3]}")
        for path, sections in object_sections:
            for sec in sections:
                if not ((sec["flags"] & 0x2) and sec["type"] != 8 and
                        sec["name"].startswith((".data", ".rodata"))):
                    continue
                hits = scan_blob(sec["data"], anchors)
                if hits:
                    object_hits += len(hits)
                    errors.append(
                        f"object {path.name} section {sec['name']} embeds ROM "
                        f"payload anchors: {hits[:2]}")
        if positive_nro is not None and pos_nro_ok:
            ph = scan_blob(positive_nro.read_bytes(), anchors)
            pos_hits = max(pos_hits, len(ph))
            if not ph:
                errors.append("positive-control NRO did not match any payload anchor")
        if positive_elf is not None and pos_elf_ok:
            ph = scan_blob(positive_elf.read_bytes(), anchors)
            pos_hits = max(pos_hits, len(ph))
            if not ph:
                errors.append("positive-control ELF did not match any payload anchor")
    return {
        "errors": errors,
        "checked_sources": checked_sources,
        "checked_objects": checked_objects,
        "anchors": len(anchors),
        "nro_hits": len(nro_hits),
        "elf_hits": len(elf_hits),
        "object_hits": object_hits,
        "positive_control_hits": pos_hits,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage")
    parser.add_argument("--elf")
    parser.add_argument("--nro")
    parser.add_argument("--map")
    parser.add_argument("--metadata")
    parser.add_argument("--rom")
    parser.add_argument("--positive-control-nro")
    parser.add_argument("--positive-control-elf")
    parser.add_argument("--require-positive-control", action="store_true")
    parser.add_argument("--overlay2-disabled", action="store_true")
    parser.add_argument("--object", action="append", default=[])
    parser.add_argument("--object-root", default="")
    args = parser.parse_args()
    opt = lambda p: pathlib.Path(p) if p else None
    result = audit(opt(args.stage), opt(args.elf), opt(args.nro), opt(args.map),
                   opt(args.metadata), opt(args.rom),
                   opt(args.positive_control_nro),
                   opt(args.positive_control_elf),
                   [pathlib.Path(p) for p in args.object],
                   opt(args.object_root),
                   args.require_positive_control,
                   overlay2=not args.overlay2_disabled)
    for err in result["errors"]:
        print(f"AUDIT payload violation: {err}")
    verdict = "PASS" if not result["errors"] else "FAIL"
    print(f"AUDIT payload phase=runtime result={verdict} "
          f"errors={len(result['errors'])} skeleton_sources={result['checked_sources']} "
          f"objects={result['checked_objects']} anchors={result['anchors']} "
          f"nro_hits={result['nro_hits']} elf_hits={result['elf_hits']} "
          f"positive_control_hits={result['positive_control_hits']}")
    return 0 if verdict == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
