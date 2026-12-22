#!/usr/bin/env python3
"""Stage the pinned mkst/sssv tree for the native ARM64 build.

This is the N04/N05 source transform. It never modifies the pinned checkout.

What it does
------------
1. Verifies the pinned revision and that the checkout has no tracked changes.
2. Copies the include tree (about 1 MB) into the build-owned stage directory and
   applies the explicit native address-model changes to copies:
     * structs.h          Sound.object becomes uintptr_t; Pos overlays w with a
                          little-endian { u16 fraction; s16 h; } anonymous struct
                          so h aliases the high 16 bits; FracIntHelper reorders
                          the physical h fields to unk2,unk0,unk6,unk4 so the
                          named halves alias the same bits of the two s32 words;
                          CmdType61.unk7 swaps its two 4-bit declarations so
                          unk0 stays the high nibble of the serialized operation
                          byte on little-endian AArch64; CmdType77 reverses its
                          byte6/byte7 bitfield declarations so the signed 5-bit
                          byte6.unk0, flags/pad and unsigned 5-bit byte7.unk0
                          keep their original big-endian N64 bit positions
     * functions.us.h     submit_graphics_task data_ptr becomes uintptr_t;
                          get_sound_by_object_and_id takes uintptr_t
     * PR/os.h            OS_K0_TO_PHYSICAL no longer narrows a host pointer
     * common.h           pulls in the project address-model header
3. Copies and patches the code files that need a source-level change:
     * main_C770.c        full-width data_ptr
     * main_10DC0.c       Sprite2D draw callers pass the live descriptor; the
                          production BASE macro stages the snapshot and encodes
                          the stable copy in w1 (no outer OS_K0_TO_PHYSICAL)
     * overlay2_78E970.c  original 32-bit address-token table
     * overlay1_6384F0.c  collision-free sound identity literal; source-faithful
                          intro trademark fade lookup (gSineTable, original layout)
     * audiomgr.c         sound identity is a full-width token
     * main_7770.c        overlay code is linked, not DMA'd over a code buffer
     * init.c / animinit.c / fontinit.c
                          segment buffers are the linked arrays, not linker
                          symbols the native link does not define
     * sssv/collision.c   enables the source-backed 1.1 (EU) guard for the
                          deleted-entity 0x7FFF collision-grid sentinel
                          unconditionally in check_collision_against_animals
     * sssv/animals/sheep.c
                          decodes the big-endian gfxanim sheep template and
                          stores the morphed target coordinates big-endian
4. Copies every generated data/*.c and replaces address-position symbol
   operands with the original 32-bit N64 token. The pinned headers, the
   extracted asset fragments and all Vtx/Mtx/texture arrays are untouched.
5. Writes a manifest with the pin, hashes and counts.

The transformed data files are still 8-byte N64 Gfx streams. They are not
"fixed" by casting or by widening packets. gfx_translate.cpp converts them at
the renderer boundary.
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
from pathlib import Path

ADDRESS_MACROS = {
    # name: zero-based index of the address argument
    "gsSPDisplayList": 0,
    "gsSPBranchList": 0,
    "gsSPVertex": 0,
    "gsSPMatrix": 0,
    "gsSPViewport": 0,
    "gsSPForceMatrix": 0,
    "gsSPLight": 0,
    "gsDPSetTextureImage": 3,
    "gsDPSetColorImage": 3,
    "gsDPSetDepthImage": 0,
    "gsSPSegment": 1,
    "gsSPBgRectCopy": 0,
    "gsSPBgRect1Cyc": 0,
    "gsSPObjSprite": 0,
    "gsSPObjRectangle": 0,
    "gsSPObjRectangleR": 0,
    "gsSPObjMatrix": 0,
    "gsSPObjSubMatrix": 0,
    "gsSPObjLoadTxtr": 0,
    "gsSPObjLoadTxSprite": 0,
    "gsSPObjLoadTxRect": 0,
    "gsSPObjLoadTxRectR": 0,
    # Composite load macros: the first argument is the texture/TLUT address.
    "gsDPLoadTextureBlock": 0,
    "gsDPLoadTextureBlockS": 0,
    "_gsDPLoadTextureBlock": 0,
    "_gsDPLoadTextureBlockTile": 0,
    "gsDPLoadMultiBlock": 0,
    "gsDPLoadMultiBlockS": 0,
    "gsDPLoadTextureBlock_4b": 0,
    "gsDPLoadTextureBlock_4bS": 0,
    "gsDPLoadMultiBlock_4b": 0,
    "gsDPLoadMultiBlock_4bS": 0,
    "_gsDPLoadTextureBlock_4b": 0,
    "gsDPLoadTextureTile": 0,
    "gsDPLoadTextureTile_4b": 0,
    "gsDPLoadMultiTile": 0,
    "gsDPLoadMultiTile_4b": 0,
    "gsDPLoadTLUT": 2,
    "gsDPLoadTLUT_pal16": 1,
    "gsDPLoadTLUT_pal256": 0,
}

SYMBOL_SUFFIX = re.compile(r"(?:^|_)D_([0-9A-Fa-f]{8})(?:_|$)")
ANY_SUFFIX = re.compile(r"_([0-9A-Fa-f]{8})(?:_|$)")
IDENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")

GPU_TYPES = {"rgba16", "rgba32", "i4", "i8", "ia16", "ci4", "ci8"}


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest().upper()


def ensure(condition, message):
    if not condition:
        raise SystemExit("stage_game_sources: " + message)


def token_from_symbol(name, symbols):
    if name in symbols:
        return symbols[name]
    match = SYMBOL_SUFFIX.search(name)
    if match:
        return int(match.group(1), 16)
    match = ANY_SUFFIX.search(name)
    if match:
        return int(match.group(1), 16)
    return None


def asset_symbols_from_yaml(path):
    """Return {asset symbol: segmented/VRAM token} from splat's yaml.

    Handles the subsegment list form `- [0xOFFSET, type, path, ...]` and the
    dict form `- { name: path, start: 0x..., type: ... }`. Only entries inside a
    code segment with a vram base are mapped.
    """
    result = {}
    vram = None
    start = None
    in_segment = False
    pending_dict = None

    def add(asset_type, asset_path, offset):
        if vram is None or start is None or offset is None:
            return
        token = vram + (offset - start)
        base = asset_path.replace("/", "_")
        if asset_type == "palette":
            result.setdefault(base + "_pal", token)
        elif asset_type in GPU_TYPES:
            result.setdefault(base + "_" + asset_type + "__png", token)
        elif asset_type == "rgba16_rnc":
            result.setdefault(base + "_rgba16_rnc_rgba16__rnc", token)
        elif asset_type == "rgba16_rnc.png":
            result.setdefault(base + "_rgba16_rnc_rgba16__rnc", token)

    for raw in open(path, encoding="utf-8", errors="replace"):
        line = raw.rstrip("\n")
        m = re.match(r"^  - name: (.+)$", line)
        if m:
            in_segment = True
            vram = None
            start = None
            pending_dict = None
            continue
        m = re.match(r"^    vram: (0x[0-9A-Fa-f]+)", line)
        if m and in_segment:
            vram = int(m.group(1), 16)
            continue
        m = re.match(r"^    start: (0x[0-9A-Fa-f]+)", line)
        if m and in_segment:
            start = int(m.group(1), 16)
            continue
        m = re.match(r"^      - \[(0x[0-9A-Fa-f]+),\s*([^,\]]+)(?:,\s*([^,\]]+))?", line)
        if m and in_segment:
            offset = int(m.group(1), 16)
            typ = m.group(2).strip()
            asset = (m.group(3) or "").strip()
            if asset.startswith("img/"):
                add(typ, asset, offset)
            continue
        m = re.match(r"^      - \{\s*name:\s*([^,]+),", line)
        if m and in_segment:
            pending_dict = m.group(1).strip()
            continue
        if pending_dict:
            m = re.match(r"^\s+start:\s*(0x[0-9A-Fa-f]+),", line)
            if m:
                offset = int(m.group(1), 16)
                add("rgba16" if pending_dict.endswith("rgba16") else "", pending_dict, offset)
            m = re.match(r"^\s+type:\s*([A-Za-z0-9_]+),", line)
            if m:
                # The dict form in this yaml puts name on the first line and
                # start/type later. Re-evaluate with the collected type.
                pass
            if line.strip().startswith("}"):
                pending_dict = None
            continue
    return result


def split_args(text, open_index):
    """Return ([(arg_text, start, end)], close_index) for a call at open_index."""
    depth = 1
    i = open_index + 1
    start = i
    args = []
    while i < len(text):
        ch = text[i]
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                args.append((text[start:i], start, i))
                return args, i
        elif ch == "," and depth == 1:
            args.append((text[start:i], start, i))
            start = i + 1
        i += 1
    return None, None


def transform_data_file(text, symbols, assets, report):
    """Replace address-position symbol operands with 32-bit N64 tokens."""
    replacements = []
    for match in re.finditer(r"\b(gs[A-Za-z0-9_]+)\s*\(", text):
        macro = match.group(1)
        if macro not in ADDRESS_MACROS:
            continue
        args, close = split_args(text, match.end() - 1)
        if args is None:
            continue
        index = ADDRESS_MACROS[macro]
        if index >= len(args):
            continue
        arg, arg_start, arg_end = args[index]
        stripped = arg.strip()
        if not IDENT.match(stripped):
            if re.match(r"^0[xX][0-9A-Fa-f]+u?$", stripped):
                continue
            report["non_identifier"].append((macro, stripped))
            continue
        token = symbols.get(stripped)
        if token is None:
            token = assets.get(stripped)
        if token is None:
            token = token_from_symbol(stripped, symbols)
        if token is None:
            report["unresolved"].append((macro, stripped))
            continue
        # Preserve the leading/trailing whitespace of the argument.
        leading = arg[: len(arg) - len(arg.lstrip())]
        trailing = arg[len(arg.rstrip()):]
        replacements.append((arg_start, arg_end, leading + "0x%08Xu" % token + trailing))
        report["replacements"] += 1
        report["tokens"][("%08X" % token)] = report["tokens"].get("%08X" % token, 0) + 1
        if (token >> 24) >= 0x80:
            report["static"].append((stripped, token))

    for start, end, new in reversed(replacements):
        text = text[:start] + new + text[end:]
    return text


def replace_once(text, old, new, label):
    ensure(old in text, "expected text not found: " + label)
    return text.replace(old, new, 1)


def replace_unique(text, old, new, label):
    count = text.count(old)
    ensure(count == 1, "expected exactly one occurrence (%d found): %s"
           % (count, label))
    return text.replace(old, new, 1)


def replace_once_in_function(text, signature, old, new, label):
    ensure(text.count(signature) == 1, "function signature not unique: " + label)
    start = text.index(signature)
    brace = text.find("{", start)
    ensure(brace != -1, "function body opening not found: " + label)
    depth = 0
    end = None
    state = "code"
    i = brace
    while i < len(text):
        ch = text[i]
        nxt = text[i + 1] if i + 1 < len(text) else ""
        if state == "code":
            if ch == "/" and nxt == "/":
                state = "line"
                i += 2
                continue
            if ch == "/" and nxt == "*":
                state = "block"
                i += 2
                continue
            if ch == '"':
                state = "string"
            elif ch == "'":
                state = "char"
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        elif state == "line":
            if ch == "\n":
                state = "code"
        elif state == "block":
            if ch == "*" and nxt == "/":
                state = "code"
                i += 2
                continue
        elif state == "string":
            if ch == "\\":
                i += 2
                continue
            if ch == '"':
                state = "code"
        elif state == "char":
            if ch == "\\":
                i += 2
                continue
            if ch == "'":
                state = "code"
        i += 1
    ensure(end is not None, "function body end not found: " + label)
    body = text[start:end]
    count = body.count(old)
    ensure(count == 1, "expected one exact match in %s, found %d: %s" % (signature, count, label))
    body = body.replace(old, new, 1)
    return text[:start] + body + text[end:]


def copy_tree(src, dst):
    if os.path.isdir(dst):
        shutil.rmtree(dst)
    shutil.copytree(src, dst)


def _replace_count(text, old, new, expected, label):
    count = text.count(old)
    ensure(count == expected,
           "%s: expected %d exact match(es), found %d" % (label, expected, count))
    return text.replace(old, new)


def transform_intro_trademark_fade(text):
    """Preserve the original N64 trademark fade table lookup on the host.

    Pinned overlay1_6384F0.c reads:
        spC7 = 0xFF - gAsinDegreesQ8Table[D_80299E08_63D4A8 + 233];

    On the original US 1.0 data layout (symbol_addrs.us.txt):
        gAsinDegreesQ8Table 0x80152040 size 0x208 (260 s16 entries)
        D_80152248          0x80152248 size 0x108 (264 bytes)
        gSineTable          0x80152350 size 0x438

    Index (counter + 233) is therefore byte offset 2*(counter + 233) from
    gAsin, i.e. gSineTable[counter - 159].  The source guards the draw to
    counter 11..248 and only applies the fade above 160, so it reads
    gSineTable[2..85]: a monotonic 247..0 RGB intensity ramp whose first zero at
    counter 244 sets the counter to 260.  The native
    AArch64 link does not preserve that adjacency and the out-of-bounds index
    lands in sAtanDegreesQ8Table float bytes (the owner-reported flicker).
    Use the original gSineTable entry explicitly; keep every counter, duration,
    alpha and transition expression untouched.
    """
    old = (
        "                        spC7 = 0xFF - "
        "gAsinDegreesQ8Table[D_80299E08_63D4A8 + 233];\n"
    )
    new = (
        "                        /* sssv-nx: the free N64 layout places\n"
        "                           gAsinDegreesQ8Table (0x208) + D_80152248 (0x108)\n"
        "                           before gSineTable, so index counter + 233 resolves\n"
        "                           to gSineTable[counter - 159]. The native layout is\n"
        "                           not contiguous; use the original source table\n"
        "                           entry explicitly without changing the fade. */\n"
        "                        spC7 = 0xFF - gSineTable[D_80299E08_63D4A8 - 159];\n"
    )
    ensure(new not in text and
               "spC7 = 0xFF - gSineTable[D_80299E08_63D4A8 - 159];" not in text,
           "intro trademark fade is already transformed")
    count = text.count(old)
    ensure(count == 1,
           "expected exactly one intro trademark fade lookup, found %d" % count)
    return text.replace(old, new, 1)


INTRO_NEWS_IMAGE_INVALIDATE = (
    "    sssvnx_gfx_invalidate_tex_cache_range(gMainDL++, "
    "(const void *)(D_80302E88 + 0x3A000), 0x28000u);\n"
)


def transform_intro_news_image_cache_invalidation(text):
    """Emit selective texture-cache invalidation after intro image unpacks.

    Pinned overlay1_6384F0.c decompresses the intro broadcast images into the
    same mutable buffer D_80302E88 + 0x3A000:
      * img_intro_newsflash           0x28000 bytes (320x256)
      * img_intro_space_station       0x25800 bytes (320x240)
      * img_intro_professor_cheese    0x25800 bytes (320x240)
      * img_intro_president_frank_bloke 0x25800 bytes (320x240)
      * img_intro_heroes_for_hire     0x28000 bytes (320x256)
    The title logo later overwrites 0x50000..0x60000 (256x128 rgba16), inside
    that same range. The region ends at +0x62000 (next is the 0x62000
    framebuffer copy), so the range covers every chunk/offset key for both
    broadcast images and the logo while preserving adjacent textures. The
    renderer executes the command in display-list order before the image draws
    of that frame; it does not clear unrelated cache entries. The pinned
    producer line is preserved verbatim and every anchor must match once.
    """
    ensure("sssvnx_gfx_invalidate_tex_cache_range(" not in text,
           "intro news-image cache invalidation is already transformed")
    anchors = (
        ("    UnpackRNC((RNC_fileptr)img_intro_newsflash_rgba16_rnc_rgba16__rnc, "
         "D_80302E88 + 0x3A000);\n", "intro newsflash unpack"),
        ("    UnpackRNC(&img_intro_heroes_for_hire_rgba16_rnc_rgba16__rnc, "
         "D_80302E88 + 0x3A000); // heroes_for_hire image\n",
         "intro heroes_for_hire unpack"),
        ("    UnpackRNC(&img_intro_space_station_rgba16_rnc_rgba16__rnc, "
         "D_80302E88 + 0x3A000); // space_station img\n",
         "intro space_station unpack"),
        ("    UnpackRNC(&img_intro_professor_cheese_rgba16_rnc_rgba16__rnc, "
         "D_80302E88 + 0x3A000); // professor_cheese\n",
         "intro professor_cheese unpack"),
        ("    UnpackRNC(&img_intro_president_frank_bloke_rgba16_rnc_rgba16__rnc, "
         "D_80302E88 + 0x3A000); // president_frank_bloke\n",
         "intro president_frank_bloke unpack"),
        ("    UnpackRNC(&img_sssv_logo_rgba16_rnc_rgba16__rnc, "
         "D_80302E88 + 0x50000); // sssv_logo\n",
         "intro sssv_logo unpack (0x50000 overlaps the invalidated range)"),
    )
    for anchor, label in anchors:
        count = text.count(anchor)
        ensure(count == 1,
               "%s: expected exactly one pinned UnpackRNC line, found %d"
               % (label, count))
        text = text.replace(anchor, anchor + INTRO_NEWS_IMAGE_INVALIDATE, 1)
    return text


def transform_images_buffers(text):
    """Size gWaterTextureBuffer for the full 0x2200-byte img_water DMA."""
    return _replace_count(
        text,
        "u8 gWaterTextureBuffer[2000]; // = 0x800DCC20; // water texture",
        "u8 gWaterTextureBuffer[0x2200]; // = 0x800DCC20; // water texture (native: 0x2200-byte img_water DMA)",
        1,
        "water texture buffer capacity",
    )


def transform_pos_little_endian(text):
    """Make the staged fixed-point Pos match the N64 high-half semantics.

    The pinned mkst/sssv header is a union of s16 h and s32 w, which relies on
    the N64 big-endian byte order so that h aliases the high 16 bits of w. On
    the little-endian native target the low 16 bits of w are addressed first,
    so overlay w with an anonymous struct whose fields are the u16 fraction
    (least-significant half) followed by s16 h (most-significant half). Both
    w and h remain lvalues; the union stays 4 bytes with 4-byte alignment.
    Require exactly one pinned definition so source drift fails closed.
    """
    old = (
        "typedef union {\n"
        "    s16 h;\n"
        "    s32 w;\n"
        "} Pos;"
    )
    new = (
        "typedef union {\n"
        "    struct { u16 fraction; s16 h; };\n"
        "    s32 w;\n"
        "} Pos;"
    )
    ensure(new not in text,
           "Pos is already transformed or contains the native layout")
    count = text.count(old)
    ensure(count == 1,
           "expected exactly one Pos definition, found %d" % count)
    return text.replace(old, new, 1)


def transform_fracint_little_endian(text):
    """Make the staged fixed-point FracIntHelper match N64 halfword aliasing.

    The pinned mkst/sssv header puts u16 h.unk0/unk4 in the high halves of the
    two s32 words w.unk0/unk4 and h.unk2/unk6 in their low halves, which works
    only on a big-endian target. On the little-endian native target the low
    half is at byte 0, so reorder the physical halfword fields to unk2, unk0,
    unk6, unk4. The two signed 32-bit words, size 8, alignment 4 and word
    offsets 0/4 stay unchanged. Require exactly one pinned definition so source
    drift fails closed.
    """
    old = (
        "typedef struct {\n"
        "    union {\n"
        "        struct {\n"
        "            s32 unk0;\n"
        "            s32 unk4;\n"
        "        } w;\n"
        "        struct {\n"
        "            u16 unk0;\n"
        "            u16 unk2;\n"
        "            u16 unk4;\n"
        "            u16 unk6;\n"
        "        } h;\n"
        "    }; // unnamed\n"
        "} FracIntHelper;"
    )
    new = (
        "typedef struct {\n"
        "    union {\n"
        "        struct {\n"
        "            s32 unk0;\n"
        "            s32 unk4;\n"
        "        } w;\n"
        "        struct {\n"
        "            u16 unk2;\n"
        "            u16 unk0;\n"
        "            u16 unk6;\n"
        "            u16 unk4;\n"
        "        } h;\n"
        "    }; // unnamed\n"
        "} FracIntHelper;"
    )
    ensure(new not in text,
           "FracIntHelper is already transformed or contains the native layout")
    count = text.count(old)
    ensure(count == 1,
           "expected exactly one FracIntHelper definition, found %d" % count)
    return text.replace(old, new, 1)


def transform_cmd61_little_endian(text):
    """Make the staged CmdType61 operation bitfields match N64 bit order.

    The pinned mkst/sssv header declares two consecutive 4-bit fields in
    unk7 in the order unk0 then unk4. On the big-endian N64, the first declared
    field occupies the high nibble of the byte; on little-endian AArch64 GCC
    and Clang the first declared field occupies the low nibble. The command
    executor treats unk0 as the first (high-nibble) operation and unk4 as the
    optional second (low-nibble) operation. Swap only those two declarations
    so the serialized operation byte is unchanged and field names retain their
    original N64 meaning, keeping size 8, field offsets and all other bytes.
    Require exactly one pinned definition so source drift fails closed.
    """
    old = (
        "typedef struct {\n"
        "    /* 0x0 */ s16 unk0;\n"
        "    /* 0x2 */ s16 unk2;\n"
        "    /* 0x4 */ s16 unk4;\n"
        "    /* 0x6 */ u8 unk6;\n"
        "    /* 0x7 */ struct {\n"
        "                u8 unk0 : 4;\n"
        "                u8 unk4 : 4;\n"
        "              } unk7;\n"
        "} CmdType61;"
    )
    new = (
        "typedef struct {\n"
        "    /* 0x0 */ s16 unk0;\n"
        "    /* 0x2 */ s16 unk2;\n"
        "    /* 0x4 */ s16 unk4;\n"
        "    /* 0x6 */ u8 unk6;\n"
        "    /* 0x7 */ struct {\n"
        "                u8 unk4 : 4;\n"
        "                u8 unk0 : 4;\n"
        "              } unk7;\n"
        "} CmdType61;"
    )
    ensure(new not in text,
           "CmdType61 is already transformed or contains the native layout")
    count = text.count(old)
    ensure(count == 1,
           "expected exactly one CmdType61 definition, found %d" % count)
    return text.replace(old, new, 1)


def transform_cmd77_little_endian(text):
    """Preserve the CmdType77 N64 bitfield positions on little-endian.

    The pinned mkst/sssv header declares byte 6 as
      s8 unk0:5; u8 unk5:1; u8 unk6:1; u8 pad7:1;
    and byte 7 as
      u8 unk0:5; u8 unk5:3;
    On the big-endian IDO/N64 target the first unk6 field occupies bits 7..3
    (signed five-bit), unk5 bit 2, unk6 bit 1, pad7 bit 0; byte 7 has
    unk0 in bits 7..3 and unk5 in bits 2..0. Verified against the original
    ROM MIPS assembly for execute_entity_command cases 0x4D/0x4E/0x4F and
    the pinned IDO 5.3 compiler output. On little-endian AArch64 GCC/Clang
    the first declared field occupies the low bits instead. Reverse only the
    declarations in each one-byte struct so the serialized wire bytes and the
    named fields keep their original meaning, preserving size (8), alignment
    (1), field offsets and every other byte. Require exactly one pinned block
    so source drift fails closed.
    """
    old = (
        "typedef struct {\n"
        "  /* 0x0 */ u8 unk0;  // lbu a0,4(s0)\n"
        "  /* 0x1 */ u8 unk1;  // lbu a1,5(s0)\n"
        "  /* 0x2 */ u8 unk2;  // lbu a2,6(s0)\n"
        "  /* 0x3 */ u8 unk3;  // lbu a3,7(s0)\n"
        "  /* 0x4 */ u8 unk4;  // 8, 9\n"
        "  /* 0x5 */ u8 unk5;\n"
        "  /* 0x6 */ struct {\n"
        "                s8  unk0 : 5;\n"
        "                u8  unk5 : 1;\n"
        "                u8  unk6 : 1;\n"
        "                u8  pad7 : 1;\n"
        "            } unk6;\n"
        "  /* 0x7 */ struct {\n"
        "                u8  unk0 : 5;\n"
        "                u8  unk5 : 3;\n"
        "            } unk7;\n"
        "} CmdType77;"
    )
    new = (
        "typedef struct {\n"
        "  /* 0x0 */ u8 unk0;  // lbu a0,4(s0)\n"
        "  /* 0x1 */ u8 unk1;  // lbu a1,5(s0)\n"
        "  /* 0x2 */ u8 unk2;  // lbu a2,6(s0)\n"
        "  /* 0x3 */ u8 unk3;  // lbu a3,7(s0)\n"
        "  /* 0x4 */ u8 unk4;  // 8, 9\n"
        "  /* 0x5 */ u8 unk5;\n"
        "  /* 0x6 */ struct {\n"
        "                u8  pad7 : 1;\n"
        "                u8  unk6 : 1;\n"
        "                u8  unk5 : 1;\n"
        "                s8  unk0 : 5;\n"
        "            } unk6;\n"
        "  /* 0x7 */ struct {\n"
        "                u8  unk5 : 3;\n"
        "                u8  unk0 : 5;\n"
        "            } unk7;\n"
        "} CmdType77;"
    )
    ensure(new not in text,
           "CmdType77 is already transformed or contains the native layout")
    count = text.count(old)
    ensure(count == 1,
           "expected exactly one CmdType77 definition, found %d" % count)
    return text.replace(old, new, 1)


def transform_collision_deleted_entity_guard(text):
    """Enable the 1.1 (EU) 0x7FFF guard in the native US 1.0 collision code.

    The pinned mkst/sssv US 1.0 source has the guard only under #ifdef
    BUGFIX (the 1.1 EU fix, commented "prevents lockup during DMA intro").
    remove_collision_list() leaves 0x7FFF in all four collisionGridCells[]
    entries of a deleted entity, and check_collision_against_animals_6C8C7C()
    otherwise uses collisionGridCells[0] as an index into the 40-entry
    gCollisionGridHeads array. On the native LP64 layout CollisionNode widens
    from 12 to 24 bytes, moving that out-of-bounds access into populated
    BSS (the overlay-1 intro image buffer). Match the 1.1 source behavior for
    both production and diagnostic staging; require the exact pinned block so
    source drift fails closed.
    """
    old = (
        "    tmp = arg0->collisionGridCells[0];\n"
        "\n"
        "#ifdef BUGFIX\n"
        "    // This check only present in 1.1 (EU) - prevents lockup during DMA intro.\n"
        "    if (arg0->collisionGridCells[0] == 0x7FFF) {\n"
        "        return 0;\n"
        "    }\n"
        "#endif\n"
    )
    new = (
        "    tmp = arg0->collisionGridCells[0];\n"
        "\n"
        "    /* sssv-nx N08 deleted-entity collision-cell guard: the pinned US 1.0\n"
        "       source omits the 1.1 (EU) guard; remove_collision_list leaves\n"
        "       0x7FFF in cell 0, which must not index the 40-entry grid. */\n"
        "    if (arg0->collisionGridCells[0] == 0x7FFF) {\n"
        "        return 0;\n"
        "    }\n"
    )
    ensure(new not in text,
           "collision deleted-entity guard is already transformed")
    count = text.count(old)
    ensure(count == 1,
           "expected exactly one collision deleted-entity guard block, found %d"
           % count)
    return text.replace(old, new, 1)


def transform_gfxspecific_buffer(text):
    """Cover every levelObjects DMA in the native segment-5 buffer.

    The original contiguous N64 BSS region was gfxspecific[16000] followed by
    D_800B49A0[8000] and D_800B68E0[16000] = 40000 bytes (0x9C40). The largest
    levelObjects segment is SMASHING_START 0x9990; INTRO _DMA_INTRO is 0x70B0.
    Native BSS ordering no longer matches the N64 source order, so the buffer
    itself must hold the full verified span.
    """
    return _replace_count(
        text,
        "u8 gfxspecific[16000];     // 0x800B0B20 -> 0x800B49A0",
        "u8 gfxspecific[0x9C40];    // native: original 16000+8000+16000 contiguous span; covers max levelObjects DMA 0x9990",
        1,
        "gfxspecific levelObjects capacity",
    )


def transform_rnc_bounded(text):
    """Append a bounded Method-1 RNC entry to the staged game decoder.

    The legacy UnpackRNC() entry is intentionally left for its old callers.
    The level loader uses sssv_native_unpack_rnc_bounded(), whose local state
    bounds every input lookahead read, Huffman lookup, raw copy and
    back-reference against the header sizes and caller capacities.
    """
    text = replace_once(
        text,
        '#include "pp.h"\n',
        '#include "pp.h"\n#include "sssvnx_level.h"\n',
        "RNC bounded include",
    )
    bounded = r'''

/* ------------------------------------------------------------------------- */
/* sssv-nx bounded Method-1 decoder (used by the level-loading boundary).     */
/* The legacy UnpackRNC() implementation above remains unchanged for its old  */
/* callers; this entry never reads or writes outside the supplied extents.    */
/* ------------------------------------------------------------------------- */

typedef struct SssvRncState {
    const uint8_t *data;
    uint32_t compressed_size;
    uint32_t read_limit;
    uint32_t pos;
    ULONG bitbuf;
    unsigned bits;
    int error;
} SssvRncState;

static ULONG SssvRncLoadLE32(SssvRncState *st, uint32_t offset) {
    uint32_t v = 0;
    uint32_t i;
    if (offset > st->read_limit) {
        st->error = -7;
        return 0;
    }
    for (i = 0; i < 4u; ++i) {
        if (offset + i < st->read_limit && offset + i < st->compressed_size + 3u) {
            v |= (uint32_t)st->data[offset + i] << (i * 8u);
        }
    }
    return (ULONG)v;
}

static WORD SssvRncInputBitsM1(SssvRncState *st, BYTE n) {
    WORD bits = 0;
    WORD mask = 1;
    while (n--) {
        if (st->error) {
            return bits;
        }
        if (st->bits == 0) {
            st->bitbuf = SssvRncLoadLE32(st, st->pos);
            if (st->error) {
                return bits;
            }
            st->pos += 2u;
            st->bits = 16u;
        }
        if (st->bitbuf & 1u) {
            bits |= mask;
        }
        mask = (WORD)(mask << 1);
        st->bitbuf >>= 1;
        st->bits--;
    }
    return bits;
}

static void SssvRncInputHuffmanTable(SssvRncState *st, huffman *table) {
    BYTE i;
    BYTE n;
    InitHuffmanTable(table, 16);
    n = (BYTE)SssvRncInputBitsM1(st, 5);
    if (st->error) {
        return;
    }
    if (n != 0) {
        if (n > 16) {
            n = 16;
        }
        for (i = 0; i < n; ++i) {
            table[i].CodeLen = (WORD)SssvRncInputBitsM1(st, 4);
            if (st->error) {
                return;
            }
        }
        MakeHuffmanCodes(table, n);
    }
}

static WORD SssvRncInputValue(SssvRncState *st, HUFFMAN_tableptr table) {
    BYTE bits = 0;
    HUFFMAN_tableptr tableptr = table;
    while (tableptr < table + 16) {
        if (tableptr->CodeLen > 0u && tableptr->CodeLen <= 16u &&
            (st->bitbuf & ((1UL << tableptr->CodeLen) - 1UL)) == tableptr->Code) {
            break;
        }
        ++tableptr;
        ++bits;
    }
    if (tableptr >= table + 16) {
        st->error = -10;
        return 0;
    }
    SssvRncInputBitsM1(st, (BYTE)tableptr->CodeLen);
    if (st->error) {
        return 0;
    }
    if (bits < 2u) {
        return (WORD)bits;
    }
    return (WORD)(SssvRncInputBitsM1(st, (BYTE)(bits - 1u)) | (1u << (bits - 1u)));
}

static int SssvRncDecodeMethod1(SssvRncState *st, uint8_t *dst, uint32_t usize) {
    huffman rawTable[16];
    huffman posTable[16];
    huffman lenTable[16];
    uint32_t outPos = 0;
    uint32_t guard = 0;

    SssvRncInputBitsM1(st, 2);
    while (!st->error && outPos < usize) {
        WORD loopCount;
        uint32_t runs;
        uint32_t run;
        if (++guard > 0x2000000u) {
            st->error = -12;
            break;
        }
        SssvRncInputHuffmanTable(st, &rawTable[0]);
        SssvRncInputHuffmanTable(st, &posTable[0]);
        SssvRncInputHuffmanTable(st, &lenTable[0]);
        if (st->error) {
            break;
        }
        loopCount = SssvRncInputBitsM1(st, 16);
        if (st->error) {
            break;
        }
        runs = (loopCount == 0) ? 65536u : (uint32_t)loopCount;
        for (run = 0; run < runs && !st->error; ++run) {
            WORD rawLen;
            uint32_t copy;
            uint32_t i;
            if (run != 0) {
                WORD posValue = SssvRncInputValue(st, &posTable[0]);
                WORD lenValue = SssvRncInputValue(st, &lenTable[0]);
                uint32_t back;
                if (st->error) {
                    break;
                }
                back = (uint32_t)posValue + 1u;
                copy = (uint32_t)lenValue + 2u;
                if (back > outPos || copy > usize - outPos) {
                    st->error = -9;
                    break;
                }
                for (i = 0; i < copy; ++i) {
                    dst[outPos + i] = dst[outPos - back + i];
                }
                outPos += copy;
            }
            rawLen = SssvRncInputValue(st, &rawTable[0]);
            if (st->error) {
                break;
            }
            copy = (uint32_t)rawLen;
            if (copy != 0u &&
                (st->pos > st->compressed_size ||
                 copy > st->compressed_size - st->pos)) {
                st->error = -7;
                break;
            }
            if (copy > usize - outPos) {
                st->error = -8;
                break;
            }
            for (i = 0; i < copy; ++i) {
                dst[outPos + i] = st->data[st->pos + i];
            }
            st->pos += copy;
            outPos += copy;
            if (outPos == usize && run + 1u == runs) {
                break;
            }
            {
                ULONG loaded = SssvRncLoadLE32(st, st->pos);
                uint32_t oldMask;
                if (st->error) {
                    break;
                }
                if (st->bits >= 32u) {
                    st->error = -12;
                    break;
                }
                oldMask = (1u << st->bits) - 1u;
                st->bitbuf = (ULONG)(((uint32_t)loaded << st->bits) +
                                     ((uint32_t)st->bitbuf & oldMask));
            }
        }
    }
    if (st->error) {
        return st->error;
    }
    if (outPos != usize) {
        return -11;
    }
    return 0;
}

int sssv_native_unpack_rnc_bounded(const uint8_t *src, uint32_t src_size,
                                   uint8_t *dst, uint32_t dst_capacity,
                                   uint32_t *out_size) {
    uint32_t usize;
    uint32_t csize;
    uint32_t avail;
    uint32_t limit;
    uint64_t needed;
    SssvRncState st;
    int rc;

    if (src == NULL || dst == NULL) {
        return -1;
    }
    if (src_size < 18u) {
        return -2;
    }
    if (src[0] != 'R' || src[1] != 'N' || src[2] != 'C') {
        return -3;
    }
    if (src[3] != 1u) {
        return -4;
    }
    usize = ((uint32_t)src[4] << 24) | ((uint32_t)src[5] << 16) |
            ((uint32_t)src[6] << 8) | (uint32_t)src[7];
    csize = ((uint32_t)src[8] << 24) | ((uint32_t)src[9] << 16) |
            ((uint32_t)src[10] << 8) | (uint32_t)src[11];
    if (usize == 0u || usize > dst_capacity) {
        return -5;
    }
    needed = (uint64_t)18u + (uint64_t)csize;
    if (csize == 0u || needed > (uint64_t)src_size) {
        return -6;
    }
    avail = src_size - 18u;
    limit = (csize < avail) ? csize : avail;
    st.data = src + 18u;
    st.compressed_size = csize;
    st.read_limit = limit;
    st.pos = 0u;
    st.bitbuf = 0;
    st.bits = 0u;
    st.error = 0;
    rc = SssvRncDecodeMethod1(&st, dst, usize);
    if (rc != 0) {
        return rc;
    }
    if (out_size != NULL) {
        *out_size = usize;
    }
    return 0;
}
'''
    return text.rstrip() + bounded


def transform_level_loader(text):
    """Replace the pinned Overlay-2 level loader with the bounded decoder."""
    text = replace_once(
        text,
        '#include "pp.h"\n',
        '#include "pp.h"\n#include "sssvnx_level.h"\n',
        "level loader bounded include",
    )

    old_loader = (
        "s32 copy_or_extract(u8 *src, u8 *dst, s32 unused) {\n"
        "    if ((src[0] == 'R') && (src[1] == 'N') && (src[2] == 'C')) {\n"
        "        UnpackRNC((RNC_fileptr)src, dst);\n"
        "    } else {\n"
        "        // swap endianness\n"
        "        memcpy_sssv(src + 4, dst, src[3] | (src[2] << 8) | (src[1] << 16) | (src[0] << 24));\n"
        "    }\n"
        "    return 1;\n"
        "}\n"
        "\n"
        "void load_level_texture_data(u8 bank, u8 level) {\n"
        "    u8 **rom_addr;\n"
        "\n"
        "    s32 pad[2] UNUSED;\n"
        "\n"
        "    u8 **rgba16mipmap;\n"
        "    u8 **rgba16regular;\n"
        "    u8 **objects;\n"
        "\n"
        "    u8 textureBank;\n"
        "    u8 var_t0;\n"
        "\n"
        "    textureBank = bank;\n"
        "    var_t0 = bank;\n"
        "\n"
        "    if (bank == SEGMENT_4) {\n"
        "        // unused segment...\n"
        "        textureBank = bank = SEGMENT_CITY;\n"
        "    }\n"
        "\n"
        "    if ((bank == SEGMENT_4) || (bank == SEGMENT_CITY)) {\n"
        "        var_t0 = bank = 0;\n"
        "    }\n"
        "\n"
        "    osSyncPrintf(\"Bank - %d Texture - %d\\n\", bank, textureBank);\n"
        "\n"
        "    level -= 1; // level index?\n"
        "\n"
        "    // biome tetures\n"
        "    rom_addr = &biomeRgba16MipmapTextures[(textureBank + textureBank) & 0xFFFF];\n"
        "    dma_read(rom_addr[0], &D_80100000, rom_addr[1] - rom_addr[0]);\n"
        "    UnpackRNC((RNC_fileptr)&D_80100000, TEXTURES_BIOME_RGBA16_MIPMAP);\n"
        "\n"
        "    rom_addr = &biomeIa16MipmapTextures[(textureBank + textureBank) & 0xFFFF];\n"
        "    dma_read(rom_addr[0], &D_80100000, rom_addr[1] - rom_addr[0]);\n"
        "    UnpackRNC((RNC_fileptr)&D_80100000, TEXTURES_BIOME_IA16_MIPMAP);\n"
        "    // load biome rgba16 non-mipmap textures\n"
        "    rom_addr = &biomeRgba16Textures[(var_t0 + var_t0) & 0xFFFF];\n"
        "    dma_read(rom_addr[0], &D_80100000, rom_addr[1] - rom_addr[0]);\n"
        "    UnpackRNC((RNC_fileptr)&D_80100000, TEXTURES_BIOME_RGBA16);\n"
        "\n"
        "    // load level rgba16 mipmapped textures\n"
        "    rgba16mipmap = levelRgba16MipmapTexturesLUT[bank];\n"
        "    // load level rgba16 textures\n"
        "    rgba16regular = levelRgba16TexturesLUT[bank];\n"
        "    // load level objects\n"
        "    objects = levelObjectsLUT[bank];\n"
        "\n"
        "    rom_addr = rgba16mipmap;\n"
        "    rom_addr += (level + level) & 0xFFFF;\n"
        "    dma_read(rom_addr[0], &D_80100000, rom_addr[1] - rom_addr[0]);\n"
        "    UnpackRNC((RNC_fileptr)&D_80100000, TEXTURES_LEVEL_RGBA16_MIPMAP);\n"
        "\n"
        "    rom_addr = rgba16regular;\n"
        "    rom_addr += (level + level) & 0xFFFF;\n"
        "    dma_read(rom_addr[0], &D_80100000, rom_addr[1] - rom_addr[0]);\n"
        "    UnpackRNC((RNC_fileptr)&D_80100000, TEXTURES_LEVEL_RGBA16);\n"
        "\n"
        "    gSegment5Base = gfxspecific;\n"
        "\n"
        "    rom_addr = objects;\n"
        "    rom_addr += (level + level) & 0xFFFF;\n"
        "    dma_read(rom_addr[0], gSegment5Base, rom_addr[1] - rom_addr[0]);\n"
        "}\n"
        "\n"
        "void load_level_data(u8 level) {\n"
        "    u8 **rom_addr;\n"
        "    s32 len;\n"
        "\n"
        "    func_8031C374_72DA24();\n"
        "\n"
        "    // 0-indexed so subtract 1\n"
        "    level = level - 1;\n"
        "\n"
        "    rom_addr = &levelData[level+level];\n"
        "    len = rom_addr[1] - rom_addr[0];\n"
        "\n"
        "    dma_read(rom_addr[0], D_80100000, len);\n"
        "    load_level_data_sections();\n"
        "    func_8031C48C_72DB3C();\n"
        "}\n"
    )
    new_loader = (
        "/* sssv-nx bounded level streams. */\n"
        "static u32 sSssvLevelSegmentBytes;\n"
        "\n"
        "static int sssv_level_copy_rom_span(u8 **rom_addr, void *dst, u32 max_bytes,\n"
        "                                    u32 *out_bytes, const char *token) {\n"
        "    char reason[32];\n"
        "    u32 bytes = 0;\n"
        "    if (sssv_native_level_span_valid((const void *)rom_addr[0],\n"
        "                                     (const void *)rom_addr[1],\n"
        "                                     (size_t)max_bytes, &bytes,\n"
        "                                     reason, sizeof(reason)) != 0) {\n"
        "        sssv_native_level_fail(reason);\n"
        "        return -1;\n"
        "    }\n"
        "    osSyncPrintf(\"SSSV_NATIVE_DMA token=%s bytes=%u\\n\", token, bytes);\n"
        "    dma_read(rom_addr[0], dst, (s32)bytes);\n"
        "    if (out_bytes != NULL) {\n"
        "        *out_bytes = bytes;\n"
        "    }\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "static int sssv_level_extract_chunk(u8 **buf, const u8 *end, u8 *dst,\n"
        "                                    u32 dst_capacity, u32 *out_bytes) {\n"
        "    char reason[32];\n"
        "    SssvLevelChunkInfo info;\n"
        "    u32 source_bytes;\n"
        "    u32 unpacked = 0;\n"
        "    if (buf == NULL || *buf == NULL || end == NULL || *buf > end) {\n"
        "        sssv_native_level_fail(\"chunk-range\");\n"
        "        return -1;\n"
        "    }\n"
        "    source_bytes = (u32)(end - *buf);\n"
        "    if (sssv_native_level_chunk_info(*buf, (size_t)source_bytes,\n"
        "                                     (size_t)dst_capacity, &info,\n"
        "                                     reason, sizeof(reason)) != 0) {\n"
        "        sssv_native_level_fail(reason);\n"
        "        return -1;\n"
        "    }\n"
        "    if (info.is_rnc) {\n"
        "        if (sssv_native_unpack_rnc_bounded(*buf, source_bytes, dst,\n"
        "                                           dst_capacity, &unpacked) != 0) {\n"
        "            sssv_native_level_fail(\"chunk-rnc-decode\");\n"
        "            return -1;\n"
        "        }\n"
        "        if (unpacked != info.uncompressed_size) {\n"
        "            sssv_native_level_fail(\"chunk-rnc-size\");\n"
        "            return -1;\n"
        "        }\n"
        "    } else {\n"
        "        if (info.uncompressed_size != 0) {\n"
        "            memcpy_sssv(*buf + 4u, dst, (s32)info.uncompressed_size);\n"
        "        }\n"
        "        unpacked = info.uncompressed_size;\n"
        "    }\n"
        "    *buf += info.compressed_total;\n"
        "    if (out_bytes != NULL) {\n"
        "        *out_bytes = unpacked;\n"
        "    }\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "static int sssv_level_load_texture(u8 **rom_addr, u8 *dst, u32 dst_offset,\n"
        "                                   u32 dst_capacity, const char *token) {\n"
        "    u32 bytes = 0;\n"
        "    u32 unpacked = 0;\n"
        "    if (dst_offset > SSSVNX_LEVEL_TEXTURE_BUFFER_BYTES ||\n"
        "        dst_capacity > SSSVNX_LEVEL_TEXTURE_BUFFER_BYTES - dst_offset) {\n"
        "        sssv_native_level_fail(\"texture-capacity\");\n"
        "        return -1;\n"
        "    }\n"
        "    if (sssv_level_copy_rom_span(rom_addr, &D_80100000,\n"
        "                                 SSSVNX_LEVEL_D80100000_CAPACITY, &bytes,\n"
        "                                 \"texture-dma\") != 0) {\n"
        "        return -1;\n"
        "    }\n"
        "    if (sssv_native_unpack_rnc_bounded((const u8 *)&D_80100000, bytes, dst,\n"
        "                                       dst_capacity, &unpacked) != 0) {\n"
        "        sssv_native_level_fail(token);\n"
        "        return -1;\n"
        "    }\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "int load_level_texture_data(s16 bank, s16 level) {\n"
        "    u8 **rom_addr;\n"
        "    s32 pad[2] UNUSED;\n"
        "    u32 bytes = 0;\n"
        "    char reason[32];\n"
        "    SssvLevelTexturePlan plan;\n"
        "\n"
        "    if (sssv_native_level_texture_plan((int)bank, (int)level, &plan,\n"
        "                                       reason, sizeof(reason)) != 0) {\n"
        "        sssv_native_level_fail(reason);\n"
        "        return -1;\n"
        "    }\n"
        "    osSyncPrintf(\"Bank - %d Texture - %d\\n\", (int)bank, plan.biome_mipmap_bank);\n"
        "\n"
        "    rom_addr = &biomeRgba16MipmapTextures[plan.biome_mipmap_pair * 2u];\n"
        "    if (sssv_level_load_texture(\n"
        "            rom_addr,\n"
        "            TEXTURES_BASE_ADDRESS + SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_BIOME_MIPMAP_BYTES,\n"
        "            \"texture-biome-mipmap\") != 0) {\n"
        "        return -1;\n"
        "    }\n"
        "    rom_addr = &biomeIa16MipmapTextures[plan.biome_ia16_pair * 2u];\n"
        "    if (sssv_level_load_texture(\n"
        "            rom_addr,\n"
        "            TEXTURES_BASE_ADDRESS + SSSVNX_LEVEL_TEXTURE_BIOME_IA16_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_BIOME_IA16_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_BIOME_IA16_BYTES,\n"
        "            \"texture-biome-ia16\") != 0) {\n"
        "        return -1;\n"
        "    }\n"
        "    rom_addr = &biomeRgba16Textures[plan.biome_regular_pair * 2u];\n"
        "    if (sssv_level_load_texture(\n"
        "            rom_addr,\n"
        "            TEXTURES_BASE_ADDRESS + SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_BIOME_REGULAR_BYTES,\n"
        "            \"texture-biome-regular\") != 0) {\n"
        "        return -1;\n"
        "    }\n"
        "    rom_addr = levelRgba16MipmapTexturesLUT[plan.lut_bank] +\n"
        "               (plan.level_index * 2u);\n"
        "    if (sssv_level_load_texture(\n"
        "            rom_addr,\n"
        "            TEXTURES_BASE_ADDRESS + SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_LEVEL_MIPMAP_BYTES,\n"
        "            \"texture-level-mipmap\") != 0) {\n"
        "        return -1;\n"
        "    }\n"
        "    rom_addr = levelRgba16TexturesLUT[plan.lut_bank] +\n"
        "               (plan.level_index * 2u);\n"
        "    if (sssv_level_load_texture(\n"
        "            rom_addr,\n"
        "            TEXTURES_BASE_ADDRESS + SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_OFFSET,\n"
        "            SSSVNX_LEVEL_TEXTURE_LEVEL_REGULAR_BYTES,\n"
        "            \"texture-level-regular\") != 0) {\n"
        "        return -1;\n"
        "    }\n"
        "    gSegment5Base = gfxspecific;\n"
        "    rom_addr = levelObjectsLUT[plan.lut_bank] + (plan.level_index * 2u);\n"
        "    if (sssv_level_copy_rom_span(rom_addr, gSegment5Base,\n"
        "                                 SSSVNX_LEVEL_OBJECTS_CAPACITY, &bytes,\n"
        "                                 \"texture-objects\") != 0) {\n"
        "        return -1;\n"
        "    }\n"
        "    return 0;\n"
        "}\n"
        "\n"
        "void load_level_data(s16 level) {\n"
        "    u8 **rom_addr;\n"
        "    u32 span = 0;\n"
        "    char reason[32];\n"
        "\n"
        "    func_8031C374_72DA24();\n"
        "    if (level < 1 || level > 36) {\n"
        "        sssv_native_level_fail(\"level-index\");\n"
        "        return;\n"
        "    }\n"
        "    rom_addr = &levelData[(level - 1) * 2];\n"
        "    if (sssv_native_level_span_valid((const void *)rom_addr[0],\n"
        "                                     (const void *)rom_addr[1],\n"
        "                                     SSSVNX_LEVEL_D80100000_CAPACITY, &span,\n"
        "                                     reason, sizeof(reason)) != 0) {\n"
        "        sssv_native_level_fail(reason);\n"
        "        return;\n"
        "    }\n"
        "    sSssvLevelSegmentBytes = span;\n"
        "    osSyncPrintf(\"SSSV_NATIVE_LEVEL enter level=%d bytes=%u\\n\", (int)level, span);\n"
        "    dma_read(rom_addr[0], D_80100000, (s32)span);\n"
        "    if (load_level_data_sections() != 0) {\n"
        "        osSyncPrintf(\"SSSV_NATIVE_LEVEL fail level=%d\\n\", (int)level);\n"
        "        return;\n"
        "    }\n"
        "    func_8031C48C_72DB3C();\n"
        "    osSyncPrintf(\"SSSV_NATIVE_LEVEL return level=%d\\n\", (int)level);\n"
        "}\n"
    )
    text = replace_once(text, old_loader, new_loader, "bounded level loader")

    # Drop old get_uncompressed_size / get_compressed_size definitions: the
    # level loader now obtains sizes only through the bounded chunk decoder.
    old_size_helpers = (
        "u32 get_uncompressed_size(u8 *arg0) {\n"
        "    if ((arg0[0] == 'R') && (arg0[1] == 'N') && (arg0[2] == 'C')) {\n"
        "        // return uncompressed length length\n"
        "        return arg0[7] | (arg0[6] << 8) | (arg0[5] << 16) | (arg0[4] << 24);\n"
        "    } else {\n"
        "        return arg0[3] | (arg0[2] << 8) | (arg0[1] << 16) | (arg0[0] << 24);\n"
        "    }\n"
        "}\n"
        "\n"
        "s32 get_compressed_size(u8 *arg0) {\n"
        "    if ((arg0[0] == 'R') && (arg0[1] == 'N') && (arg0[2] == 'C')) {\n"
        "        // return compressed length length + RNC header size (18 bytes)\n"
        "        return (arg0[11] | (arg0[10] << 8) | (arg0[9] << 16) | (arg0[8] << 24)) + HEADERLEN;\n"
        "    } else {\n"
        "        return (arg0[3] | (arg0[2] << 8) | (arg0[1] << 16) | (arg0[0] << 24)) + 4;\n"
        "    }\n"
        "}\n"
        "\n"
    )
    text = replace_once(text, old_size_helpers, "", "remove unbounded size helpers")

    text = replace_once(
        text,
        "// Level streams are a sequence of tagged payloads; svle writes them in this\n"
        "// order: .dat, .mat, .map, .cmd, .cob, .can, .joi, .rng, .cha, .paf,\n"
        "// geo, .cam, type 14, type 15, then type 3 as the terminator.\n"
        "void load_level_data_sections(void) {\n",
        "// Level streams are a sequence of tagged payloads; svle writes them in this\n"
        "// order: .dat, .mat, .map, .cmd, .cob, .can, .joi, .rng, .cha, .paf,\n"
        "// geo, .cam, type 14, type 15, then type 3 as the terminator.\n"
        "#define SSSV_LEVEL_EXTRACT_OR_FAIL() \\\n"
        "    do { \\\n"
        "        if (sssv_level_extract_chunk(&buf, buf_end, (u8 *)base, \\\n"
        "                                     SSSVNX_LEVEL_D80100000_CAPACITY, \\\n"
        "                                     &payloadLength) != 0) { \\\n"
        "            goto sssv_level_fail; \\\n"
        "        } \\\n"
        "    } while (0)\n"
        "\n"
        "int load_level_data_sections(void) {\n",
        "level sections signature and extract macro",
    )

    text = replace_once(
        text,
        "    s16 i;\n"
        "    u8  done; // sp85\n"
        "    s16 j;\n"
        "\n"
        "    u16 count;\n"
        "    s16 length;\n",
        "    u8  done; // sp85\n"
        "    s16 j;\n"
        "\n"
        "    s16 length;\n",
        "level sections remove unused locals",
    )
    text = replace_once(
        text,
        "    s16 type15EntryCount;\n"
        "    u16 count2;\n",
        "    u16 count2;\n",
        "level sections remove type15 temp",
    )
    text = replace_once(
        text,
        "    s32 payloadLength;\n"
        "    s32 sectionType;\n",
        "    u32 payloadLength;\n"
        "    u32 sectionCount;\n"
        "    u32 sectionBytes;\n"
        "    const u8 *buf_end;\n"
        "    char reason[32];\n"
        "    int failed;\n"
        "    s32 sectionType;\n",
        "level sections locals",
    )

    text = replace_once(
        text,
        "    base = (DataSection *)&D_80100000;\n"
        "\n"
        "    copy_or_extract((u8 *)base, (u8 *)gFramebuffer, 0x25800);\n"
        "    buf = gFramebuffer[0];\n"
        "\n"
        "    startingAnimalIndex = gNumAnimalsInLevel;\n"
        "    done = 0;\n"
        "\n"
        "    do {\n"
        "        sectionType = *buf++;\n"
        "\n"
        "        switch (sectionType) {\n",
        "    base = (DataSection *)&D_80100000;\n"
        "\n"
        "    {\n"
        "        u8 *outer_src = (u8 *)base;\n"
        "        const u8 *outer_end;\n"
        "        u32 outer_bytes = 0;\n"
        "        if (sSssvLevelSegmentBytes == 0) {\n"
        "            sssv_native_level_fail(\"level-empty\");\n"
        "            return -1;\n"
        "        }\n"
        "        outer_end = outer_src + sSssvLevelSegmentBytes;\n"
        "        if (sssv_level_extract_chunk(&outer_src, outer_end, gFramebuffer[0],\n"
        "                                     sizeof(gFramebuffer[0]), &outer_bytes) != 0) {\n"
        "            return -1;\n"
        "        }\n"
        "        buf = gFramebuffer[0];\n"
        "        buf_end = buf + outer_bytes;\n"
        "    }\n"
        "\n"
        "    startingAnimalIndex = gNumAnimalsInLevel;\n"
        "    done = 0;\n"
        "    failed = 0;\n"
        "\n"
        "    do {\n"
        "        if (buf >= buf_end) {\n"
        "            sssv_native_level_fail(\"section-tag\");\n"
        "            failed = 1;\n"
        "            break;\n"
        "        }\n"
        "        sectionType = *buf++;\n"
        "\n"
        "        switch (sectionType) {\n",
        "outer bounded extraction",
    )

    # Replace the shared copy/extract pair inside section cases.
    old_extract = (
        "            copy_or_extract(buf, (u8 *)base, 0x25800);\n"
        "            buf += get_compressed_size(buf);\n"
    )
    extract_count = text.count(old_extract)
    ensure(extract_count > 0, "no section extract pairs found")
    text = text.replace(old_extract, "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n")

    # Remove the three pre-read size helpers; extract fills payloadLength.
    old_pre = (
        "            payloadLength = get_uncompressed_size(buf);\n"
    )
    pre_count = text.count(old_pre)
    ensure(pre_count == 3, "unexpected pre-extract size helper count %d" % pre_count)
    text = text.replace(old_pre, "")

    # Case 0: .cob
    text = replace_once(
        text,
        "        case 0: /* .cob: static objects */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            length = base->s.count;\n"
        "            cob = (struct090*) base->s.payload;\n"
        "\n"
        "            while (length-- > 0) {\n"
        "                if (D_801E9EB8.unk0[cob->id].orientationMode == 5) {\n",
        "        case 0: /* .cob: static objects */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_cob((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            length = (s16)sectionCount;\n"
        "            cob = (struct090*) base->s.payload;\n"
        "\n"
        "            while (length-- > 0) {\n"
        "                if (cob->id >= SSSVNX_LEVEL_OBJECT_DATA_COUNT) {\n"
        "                    sssv_native_level_fail(\"cob-object-id\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                if (cob->commandReferenceIdx != 0 &&\n"
        "                    ((u32)cob->commandReferenceIdx - 1u >= (u32)D_803E8E54 ||\n"
        "                     (u32)cob->commandsLength >\n"
        "                         (u32)D_803E8E54 - 1u -\n"
        "                             ((u32)cob->commandReferenceIdx - 1u))) {\n"
        "                    sssv_native_level_fail(\"cob-command-ref\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                if (cob->unk12 > D_803E8E54) {\n"
        "                    sssv_native_level_fail(\"cob-cmd-index\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                if (D_801E9EB8.unk0[cob->id].orientationMode == 5) {\n",
        "cob decode and bounds",
    )
    text = replace_once(
        text,
        "                obj = spawn_object(\n"
        "                    cob->id,\n"
        "                    cob->x,\n"
        "                    cob->z,\n"
        "                    cob->y,\n"
        "                    0, // xVel\n"
        "                    0, // zVel\n"
        "                    0, // yVel\n"
        "                    cob->zRotation,\n"
        "                    cob->angle,\n"
        "                    cob->scale);\n"
        "\n"
        "                if (cob->id == OBJECT_ENTRANCE_TELEPORTER) {\n",
        "                obj = spawn_object(\n"
        "                    cob->id,\n"
        "                    cob->x,\n"
        "                    cob->z,\n"
        "                    cob->y,\n"
        "                    0, // xVel\n"
        "                    0, // zVel\n"
        "                    0, // yVel\n"
        "                    cob->zRotation,\n"
        "                    cob->angle,\n"
        "                    cob->scale);\n"
        "                if (obj == NULL) {\n"
        "                    sssv_native_level_fail(\"cob-spawn-null\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "\n"
        "                if (cob->id == OBJECT_ENTRANCE_TELEPORTER) {\n",
        "cob spawn null check",
    )

    # Case 1: .can
    text = replace_once(
        text,
        "        case 1: /* .can: animal spawns */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            length = base->s.count;\n"
        "            can = (struct091*) base->s.payload;\n"
        "\n"
        "            while (length-- > 0) {\n"
        "                CmdWrapper *cmdWrapper;\n"
        "                spawn_animal(\n",
        "        case 1: /* .can: animal spawns */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_can((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            length = (s16)sectionCount;\n"
        "            can = (struct091*) base->s.payload;\n"
        "\n"
        "            while (length-- > 0) {\n"
        "                CmdWrapper *cmdWrapper;\n"
        "                if ((s32)gNumAnimalsInLevel + (s32)length + 1 >\n"
        "                        (s32)SSSVNX_LEVEL_ANIMAL_SLOT_CAPACITY) {\n"
        "                    sssv_native_level_fail(\"can-capacity\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                if (can->id >= SSSVNX_LEVEL_ANIMAL_DEF_COUNT) {\n"
        "                    sssv_native_level_fail(\"can-id\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                if ((can->unkC != 0 && can->unkC > D_803E8E54) ||\n"
        "                    can->unkE > D_803E8E54) {\n"
        "                    sssv_native_level_fail(\"can-command-ref\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                spawn_animal(\n",
        "can decode and command bounds",
    )

    # Case 2: .joi
    text = replace_once(
        text,
        "        case 2: /* .joi: links/joints between objects and animals */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            length = base->s.count;\n"
        "            joi = (struct092*) base->s.payload;\n",
        "        case 2: /* .joi: links/joints between objects and animals */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_joi((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            length = (s16)sectionCount;\n"
        "            joi = (struct092*) base->s.payload;\n",
        "joi decode",
    )
    text = replace_once(
        text,
        "            while (length-- > 0) {\n"
        "                if (joi->parent >= 1000) {\n",
        "            while (length-- > 0) {\n"
        "                if (startingAnimalIndex > gNumAnimalsInLevel ||\n"
        "                    (joi->parent >= 1000 &&\n"
        "                     (u32)(joi->parent - 1000) >=\n"
        "                         (u32)(gNumAnimalsInLevel - startingAnimalIndex)) ||\n"
        "                    (joi->parent < 1000 &&\n"
        "                     joi->parent > SSSVNX_LEVEL_OBJECT_ENTITY_COUNT - 1u) ||\n"
        "                    (joi->child >= 1000 &&\n"
        "                     (u32)(joi->child - 1000) >=\n"
        "                         (u32)(gNumAnimalsInLevel - startingAnimalIndex)) ||\n"
        "                    (joi->child < 1000 &&\n"
        "                     joi->child > SSSVNX_LEVEL_OBJECT_ENTITY_COUNT - 1u) ||\n"
        "                    joi->referenceIdx >=\n"
        "                        SSSVNX_LEVEL_JOI_REFERENCE_CAPACITY) {\n"
        "                    sssv_native_level_fail(\"joi-ref\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                if (joi->parent >= 1000) {\n",
        "joi semantic reference checks",
    )

    # Case 4: .cmd
    old_cmd = (
        "        case 4:  /* .cmd */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            count = base->u.count;\n"
        "\n"
        "            func_80314788_725E38(); // zero out D_803E4D40 amongst other things\n"
        "            memcpy_sssv((u8 *)base->s.payload, (u8*)D_803E4D40, count);\n"
        "\n"
        "            D_803E8E54 = count / sizeof(CmdWrapper);\n"
    )
    new_cmd = (
        "        case 4:  /* .cmd */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            func_80314788_725E38(); // zero out D_803E4D40 amongst other things\n"
        "            if (sssv_native_decode_level_commands((const u8 *)base,\n"
        "                                                  payloadLength,\n"
        "                                                  (u8 *)D_803E4D40,\n"
        "                                                  SSSVNX_LEVEL_COMMAND_CAPACITY *\n"
        "                                                      SSSVNX_LEVEL_COMMAND_RECORD_BYTES,\n"
        "                                                  &sectionCount, reason,\n"
        "                                                  sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            D_803E8E54 = (u16)sectionCount;\n"
    )
    text = replace_once(text, old_cmd, new_cmd, "cmd decode")
    old_cmd_loop = (
        "            for (j = 0; j < D_803E8E54; j++) {\n"
        "                if ((*(CmdWrapper*)((u8*)D_803E4D40 + j * 10)).type == 24) {\n"
    )
    new_cmd_loop = (
        "            for (j = 0; j < D_803E8E54; j++) {\n"
        "                {\n"
        "                    CmdWrapper *cmdCheck =\n"
        "                        (CmdWrapper *)((u8 *)D_803E4D40 + j * 10);\n"
        "                    if ((cmdCheck->type == 16 &&\n"
        "                         cmdCheck->cmd.type16.id >=\n"
        "                             SSSVNX_LEVEL_OBJECT_DATA_COUNT) ||\n"
        "                        (cmdCheck->type == 17 &&\n"
        "                         cmdCheck->cmd.type17.id >=\n"
        "                             SSSVNX_LEVEL_OBJECT_DATA_COUNT) ||\n"
        "                        (cmdCheck->type == 0x5F &&\n"
        "                         cmdCheck->cmd.type95.unk0 >=\n"
        "                             SSSVNX_LEVEL_ANIMAL_DEF_COUNT) ||\n"
        "                        (cmdCheck->type == 0x60 &&\n"
        "                         cmdCheck->cmd.type96.id >=\n"
        "                             SSSVNX_LEVEL_ANIMAL_DEF_COUNT) ||\n"
        "                        (cmdCheck->type == 14 &&\n"
        "                         cmdCheck->cmd.type14.unk0 >= D_803E8E54) ||\n"
        "                        (cmdCheck->type == 72 &&\n"
        "                         cmdCheck->cmd.type72.unk0 >= D_803E8E54)) {\n"
        "                        sssv_native_level_fail(\"cmd-index\");\n"
        "                        goto sssv_level_fail;\n"
        "                    }\n"
        "                }\n"
        "                if ((*(CmdWrapper*)((u8*)D_803E4D40 + j * 10)).type == 24) {\n"
    )
    text = replace_once(text, old_cmd_loop, new_cmd_loop,
                        "command semantic index checks")

    # Case 5: .rng
    old_rng = (
        "        case 5: /* .rng */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            rangeCount = base->u.count;\n"
        "\n"
        "            memcpy_sssv((u8 *)base->s.payload, (u8*)&gLevelRegions, rangeCount * sizeof(LevelRegion));\n"
        "\n"
        "            gLevelRegions[rangeCount].unk2 = 245;\n"
        "            gLevelRegions[rangeCount].unk5 = 245;\n"
    )
    new_rng = (
        "        case 5: /* .rng */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_rng((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            rangeCount = (s16)sectionCount;\n"
        "            memcpy_sssv((u8 *)base->s.payload, (u8*)&gLevelRegions,\n"
        "                        sectionCount * sizeof(LevelRegion));\n"
        "\n"
        "            gLevelRegions[rangeCount].unk2 = 245;\n"
        "            gLevelRegions[rangeCount].unk5 = 245;\n"
    )
    text = replace_once(text, old_rng, new_rng, "rng decode")

    # Case 6: .paf
    old_paf = (
        "        case 6: /* .paf: variable-length waypoint paths */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            count2 = base->u.count;\n"
        "            paf2 = paf = (u8 *)base->s.payload;\n"
    )
    new_paf = (
        "        case 6: /* .paf: variable-length waypoint paths */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_paf((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, &sectionBytes,\n"
        "                                             reason, sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            count2 = (u16)sectionCount;\n"
        "            paf2 = paf = (u8 *)base->s.payload;\n"
    )
    text = replace_once(text, old_paf, new_paf, "paf decode")
    old_paf_tail = (
        "            // NOTE: no boundary check that pafBytesUsed < sizeof(gWaypointPathBuffer)!\n"
        "            memcpy_sssv(paf2, (u8*)gWaypointPathBuffer, pafBytesUsed);\n"
        "            gWaypointPathCount = count2;\n"
    )
    new_paf_tail = (
        "            if ((u32)pafBytesUsed != sectionBytes) {\n"
        "                sssv_native_level_fail(\"paf-used\");\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            memcpy_sssv(paf2, (u8*)gWaypointPathBuffer, pafBytesUsed);\n"
        "            gWaypointPathCount = count2;\n"
    )
    text = replace_once(text, old_paf_tail, new_paf_tail, "paf used-size check")

    # Case 7: .cha
    text = replace_once(
        text,
        "        case 7: /* .cha: dynamic/hanging objects */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            length = base->s.count;\n"
        "            cha = (struct097*) base->s.payload;\n",
        "        case 7: /* .cha: dynamic/hanging objects */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_cha((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            length = (s16)sectionCount;\n"
        "            cha = (struct097*) base->s.payload;\n",
        "cha decode",
    )
    text = replace_once(
        text,
        "            while (length-- > 0) {\n"
        "                // s32 a0, a1, a2, a3;\n",
        "            while (length-- > 0) {\n"
        "                if ((cha->unkE != -1 &&\n"
        "                     (cha->unkE < 0 ||\n"
        "                      (u16)cha->unkE >\n"
        "                          SSSVNX_LEVEL_OBJECT_ENTITY_COUNT - 1u)) ||\n"
        "                    (cha->unk16 != -1 &&\n"
        "                     (cha->unk16 < 0 ||\n"
        "                      (u16)cha->unk16 >\n"
        "                          SSSVNX_LEVEL_OBJECT_ENTITY_COUNT - 1u))) {\n"
        "                    sssv_native_level_fail(\"cha-ref\");\n"
        "                    goto sssv_level_fail;\n"
        "                }\n"
        "                // s32 a0, a1, a2, a3;\n",
        "cha semantic reference checks",
    )

    # Case 9: .map
    text = replace_once(
        text,
        "        case 9: /* .map: 65x97 terrain points copied into D_803C0740[4..68][8..104] */\n"
        "            initialize_water_wave_tables();\n"
        "\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            func_8029ACC8_6AC378();\n",
        "        case 9: /* .map: 65x97 terrain points copied into D_803C0740[4..68][8..104] */\n"
        "            initialize_water_wave_tables();\n"
        "\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "            if (sssv_native_validate_level_map((size_t)payloadLength,\n"
        "                                               sizeof(D_803C0740), reason,\n"
        "                                               sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "\n"
        "            func_8029ACC8_6AC378();\n",
        "map validation",
    )

    # Case 10: geo
    text = replace_once(
        text,
        "        case 10: /* level geo */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            // process_level_geo()\n"
        "            func_80344240_7558F0();\n",
        "        case 10: /* level geo */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_geo((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            // process_level_geo()\n"
        "            func_80344240_7558F0();\n",
        "geo decode",
    )

    # Case 11: .mat
    text = replace_once(
        text,
        "        case 11: /* .mat: 256 material entries; map cells index this table via unk2/unk3 */\n"
        "            func_80304170_715820();\n"
        "\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            memcpy_sssv((u8 *)base, (u8*)&D_803E1D30, payloadLength);\n",
        "        case 11: /* .mat: 256 material entries; map cells index this table via unk2/unk3 */\n"
        "            func_80304170_715820();\n"
        "\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "            if (sssv_native_validate_level_mat((size_t)payloadLength,\n"
        "                                               256u * sizeof(struct064), reason,\n"
        "                                               sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            memcpy_sssv((u8 *)base, (u8*)&D_803E1D30, payloadLength);\n",
        "mat validation",
    )

    # Case 12: .dat
    text = replace_once(
        text,
        "        case 12: /* .dat: first 0xA0 bytes of LevelConfig */\n"
        "            func_80304194_715844();\n"
        "\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            memcpy_sssv((u8 *)base, (u8*)&D_803F2D50, payloadLength);\n"
        "            D_803F2D50.fovY = D_803F2D50.sourceFovY;\n"
        "            load_level_texture_data(D_803F2D50.segment, D_803F2D50.textureBank);\n"
        "            break;\n",
        "        case 12: /* .dat: first 0xA0 bytes of LevelConfig */\n"
        "            func_80304194_715844();\n"
        "\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "            if (sssv_native_decode_level_dat((const u8 *)base, payloadLength,\n"
        "                                             (u8 *)&D_803F2D50,\n"
        "                                             sizeof(D_803F2D50), reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            D_803F2D50.fovY = D_803F2D50.sourceFovY;\n"
        "            if (load_level_texture_data(D_803F2D50.segment,\n"
        "                                        D_803F2D50.textureBank) != 0) {\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            break;\n",
        "dat decode and texture validation",
    )

    # Case 13: .cam
    old_cam = (
        "        case 13: /* .cam: count followed by struct105 camera regions and struct074 camera config */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            payloadLength = base->s.count;\n"
        "            payload = base->s.payload;\n"
        "\n"
        "            bzero_sssv((u8*)&D_803A6D14_7B83C4, sizeof(D_803A6D14_7B83C4));\n"
        "            bzero_sssv((u8*)&D_803A7114_7B87C4, sizeof(D_803A7114_7B87C4));\n"
        "\n"
        "            memcpy_sssv((u8 *)payload, (u8*)&D_803A6D14_7B83C4, payloadLength * sizeof(struct105));\n"
        "            payload += ((payloadLength * sizeof(struct105)) >> 1);\n"
        "            memcpy_sssv((u8 *)payload, (u8*)&D_803A7114_7B87C4, payloadLength * sizeof(struct074));\n"
    )
    new_cam = (
        "        case 13: /* .cam: count followed by struct105 camera regions and struct074 camera config */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_cam((u8 *)base, payloadLength,\n"
        "                                             &sectionCount, reason,\n"
        "                                             sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            payload = base->s.payload;\n"
        "\n"
        "            bzero_sssv((u8*)&D_803A6D14_7B83C4, sizeof(D_803A6D14_7B83C4));\n"
        "            bzero_sssv((u8*)&D_803A7114_7B87C4, sizeof(D_803A7114_7B87C4));\n"
        "\n"
        "            memcpy_sssv((u8 *)payload, (u8*)&D_803A6D14_7B83C4,\n"
        "                        sectionCount * sizeof(struct105));\n"
        "            payload = (s16 *)((u8 *)base + 2u +\n"
        "                              sectionCount * sizeof(struct105));\n"
        "            memcpy_sssv((u8 *)payload, (u8*)&D_803A7114_7B87C4,\n"
        "                        sectionCount * sizeof(struct074));\n"
    )
    text = replace_once(text, old_cam, new_cam, "cam decode")

    # Case 14: type 14
    text = replace_once(
        text,
        "        case 14: /* unknown 2048-byte table copied to D_803E2930 */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "            memcpy_sssv((u8 *)base, (u8*)&D_803E2930,  payloadLength);\n",
        "        case 14: /* unknown 2048-byte table copied to D_803E2930 */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "            if (sssv_native_decode_level_type14((u8 *)base, payloadLength,\n"
        "                                                reason, sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            memcpy_sssv((u8 *)base, (u8*)&D_803E2930, payloadLength);\n",
        "type14 decode",
    )

    # Case 15: type 15
    old_t15 = (
        "        case 15: /* unknown; every svle-unpacked level seen has the same payload */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            type15EntryCount = base->s.count;\n"
        "            payload = base->s.payload;\n"
        "\n"
        "            memcpy_sssv((u8 *)payload, (u8*)D_803B1D20_7C33D0, type15EntryCount * sizeof(u64));\n"
        "            break;\n"
    )
    new_t15 = (
        "        case 15: /* unknown; every svle-unpacked level seen has the same payload */\n"
        "            SSSV_LEVEL_EXTRACT_OR_FAIL();\n"
        "\n"
        "            if (sssv_native_decode_level_type15((u8 *)base,\n"
        "                                                payloadLength, &sectionCount,\n"
        "                                                reason, sizeof(reason)) != 0) {\n"
        "                sssv_native_level_fail(reason);\n"
        "                goto sssv_level_fail;\n"
        "            }\n"
        "            payload = base->s.payload;\n"
        "\n"
        "            memcpy_sssv((u8 *)payload, (u8*)D_803B1D20_7C33D0,\n"
        "                        sectionCount * sizeof(u64));\n"
        "            break;\n"
    )
    text = replace_once(text, old_t15, new_t15, "type15 decode")

    # Terminator / default / loop close.
    old_tail = (
        "        default:\n"
        "            // unknown type\n"
        "            done = 1;\n"
        "            break;\n"
        "        }\n"
        "    } while (!done);\n"
        "}\n"
    )
    new_tail = (
        "        default:\n"
        "            // unknown type\n"
        "            sssv_native_level_fail(\"section-type\");\n"
        "            failed = 1;\n"
        "            done = 1;\n"
        "            break;\n"
        "        }\n"
        "    } while (!done && !failed);\n"
        "\n"
        "    if (failed) {\n"
        "sssv_level_fail:\n"
        "        return -1;\n"
        "    }\n"
        "    if (!done) {\n"
        "        sssv_native_level_fail(\"section-terminator\");\n"
        "        return -1;\n"
        "    }\n"
        "    return 0;\n"
        "}\n"
    )
    text = replace_once(text, old_tail, new_tail, "level sections tail")

    ensure("copy_or_extract(" not in text, "staged loader still calls copy_or_extract")
    ensure("get_uncompressed_size(" not in text, "staged loader still calls get_uncompressed_size")
    ensure("get_compressed_size(" not in text, "staged loader still calls get_compressed_size")
    old_collision = (
        "    osWritebackDCacheAll();\n"
        "    dma_read(_model_collision_rncSegmentRomStart, D_80100000, _model_collision_rncSegmentRomEnd - _model_collision_rncSegmentRomStart);\n"
        "    UnpackRNC((RNC_fileptr)D_80100000, (u8*)gFramebuffer);\n"
    )
    new_collision = (
        "    {\n"
        "        char collision_reason[32];\n"
        "        u32 collision_span = 0;\n"
        "        u32 collision_unpacked = 0;\n"
        "        if (sssv_native_level_span_valid(\n"
        "                (const void *)_model_collision_rncSegmentRomStart,\n"
        "                (const void *)_model_collision_rncSegmentRomEnd,\n"
        "                SSSVNX_LEVEL_D80100000_CAPACITY, &collision_span,\n"
        "                collision_reason, sizeof(collision_reason)) != 0) {\n"
        "            sssv_native_level_fail(collision_reason);\n"
        "            return;\n"
        "        }\n"
        "        osWritebackDCacheAll();\n"
        "        dma_read(_model_collision_rncSegmentRomStart, D_80100000,\n"
        "                 (s32)collision_span);\n"
        "        if (sssv_native_unpack_rnc_bounded(\n"
        "                (const u8 *)&D_80100000, collision_span,\n"
        "                (u8 *)gFramebuffer, sizeof(gFramebuffer[0]),\n"
        "                &collision_unpacked) != 0) {\n"
        "            sssv_native_level_fail(\"collision-rnc\");\n"
        "            return;\n"
        "        }\n"
        "    }\n"
    )
    text = replace_once(text, old_collision, new_collision,
                        "bounded model-collision RNC")
    ensure("UnpackRNC(" not in text, "staged level loader still calls legacy UnpackRNC")
    return text


def transform_variables_header(text):
    """Keep the staged gWaterTextureBuffer declaration consistent with images.c."""
    return _replace_count(
        text,
        "extern u8   gWaterTextureBuffer[2000];",
        "extern u8   gWaterTextureBuffer[0x2200]; // native: 0x2200-byte img_water DMA",
        1,
        "water texture buffer declaration",
    )


def transform_hilites_kseg_pointers(text):
    """Replace N64 KSEG masks on the hilite LookAt host pointers.

    The pinned source masks ``&gDisplayListContext->lookAts[usedHilites]``
    with ``0x1FFFFFFF`` (KSEG0/KSEG1 to N64 physical RDRAM). On the 64-bit
    native target that strips the high host bits and leaves an unmapped low
    address that the token registry later resolves as if it were a real
    pointer. Pass the live LookAt Light elements so the compat macros intern
    the full host pointer as a 32-bit token. Require both exact statements and
    no surviving mask so source drift fails staging.
    """
    old_x = (
        "        gSPLookAtX(gOpaqueDL++, (s32)&gDisplayListContext->lookAts"
        "[gDisplayListContext->usedHilites] & 0x1FFFFFFF);"
    )
    new_x = (
        "        gSPLookAtX(gOpaqueDL++, &gDisplayListContext->lookAts"
        "[gDisplayListContext->usedHilites].l[0]);"
    )
    old_y = (
        "        gSPLookAtY(gOpaqueDL++, ((s32)&gDisplayListContext->lookAts"
        "[gDisplayListContext->usedHilites] & 0x1FFFFFFF) + 16);"
    )
    new_y = (
        "        gSPLookAtY(gOpaqueDL++, &gDisplayListContext->lookAts"
        "[gDisplayListContext->usedHilites].l[1]);"
    )
    text = _replace_count(text, old_x, new_x, 1, "hilites LookAtX pointer")
    text = _replace_count(text, old_y, new_y, 1, "hilites LookAtY pointer")
    ensure("0x1FFFFFFF" not in text,
           "hilites.c still contains a KSEG pointer mask after staging")
    return text


def transform_teleporters_kseg_pointers(text):
    """Remove the KSEG mask on the teleporter vertex host pointer."""
    old = (
        "        gSPVertex((*dl)++, (s32)&gDisplayListContext->unk303F0"
        "[(i * 30) - (i * 6)] & 0x1FFFFFFF, 30, 0);"
    )
    new = (
        "        gSPVertex((*dl)++, &gDisplayListContext->unk303F0"
        "[(i * 30) - (i * 6)], 30, 0);"
    )
    text = _replace_count(text, old, new, 1, "teleporters vertex pointer")
    ensure("0x1FFFFFFF" not in text,
           "teleporters.c still contains a KSEG pointer mask after staging")
    return text


def transform_tortoise_kseg_pointers(text):
    """Remove the KSEG mask on the tortoise CI texture host pointer."""
    old = "(u32)img_D_01036C90_70560_ci8__png & 0x1FFFFFFF"
    new = "img_D_01036C90_70560_ci8__png"
    text = _replace_count(text, old, new, 1, "tortoise texture pointer")
    ensure("0x1FFFFFFF" not in text,
           "animals/tortoise.c still contains a KSEG pointer mask after staging")
    return text


SHEEP_MORPH_ORIGINAL = (
    "void func_803622DC_77398C(void) {\n"
    "    s16 temp_s0;\n"
    "    s16 temp_s1;\n"
    "    s16 temp_s2;\n"
    "    s16 temp_f6;\n"
    "\n"
    "    s16 i;\n"
    "\n"
    "    Vtx *vtx1;\n"
    "    Vtx *vtx2;\n"
    "\n"
    "    s16 new_var2;\n"
    "\n"
    "    static u16 D_803F2EF0;\n"
    "\n"
    "    if (D_803F2EF0 != gGameplayTick) {\n"
    "        D_803F2EF0 = gGameplayTick;\n"
    "\n"
    "        vtx1 = (Vtx*)(D_801D9EC4 + SEGMENT_OFFSET(D_04002F28_CA958));\n"
    "        vtx2 = (Vtx*)(D_801D9EC4 + SEGMENT_OFFSET(D_040029D0_CA400));\n"
    "\n"
    "        for (i = 0; i < 52; i++) {\n"
    "            u8 temp_a3 = (vtx1[i].n.ob[0] << 1) & 0xFF;\n"
    "\n"
    "            vtx2[i].n.ob[0] = vtx1[i].n.ob[0] + ((vtx1[i].n.ob[0] * (SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7)) >> 0xC);\n"
    "            vtx2[i].n.ob[1] = vtx1[i].n.ob[1] + ((vtx1[i].n.ob[1] * (SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7)) >> 0xC);\n"
    "            vtx2[i].n.ob[2] = vtx1[i].n.ob[2] + ((vtx1[i].n.ob[2] * (SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7)) >> 0xC);\n"
    "\n"
    "            temp_s0 = vtx1[i].n.n[0];\n"
    "            temp_s1 = vtx1[i].n.n[1];\n"
    "            temp_s2 = vtx1[i].n.n[2];\n"
    "\n"
    "            temp_s0 += ((SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7) >> 2);\n"
    "            temp_s1 += ((COS((temp_a3 << 3) + (D_803D5540 << 3)) >> 7) >> 2);\n"
    "            temp_s2 -= ((SIN((temp_a3 << 3) + (D_803D5540 << 3)) >> 7) >> 2);\n"
    "\n"
    "            temp_f6 = sqrtf(SQ(temp_s0) + SQ(temp_s1) + SQ(temp_s2));\n"
    "\n"
    "            temp_s0 = (temp_s0 * 0x7F)  / temp_f6;\n"
    "            temp_s1 = (temp_s1 * 0x7F)  / temp_f6;\n"
    "            temp_s2 = (temp_s2 * 0x7F)  / temp_f6;\n"
    "\n"
    "            vtx2[i].n.n[0] = temp_s0;\n"
    "            vtx2[i].n.n[1] = temp_s1;\n"
    "            vtx2[i].n.n[2] = temp_s2;\n"
    "        }\n"
    "    }\n"
    "}\n"
)

SHEEP_MORPH_TRANSFORMED = (
    "/* sssv-nx: gfxanim holds raw big-endian cartridge\n"
    "   vertices and stays registered as a big-endian range for the display-list\n"
    "   translator. Read template coordinates from big-endian bytes and encode\n"
    "   the target coordinates back to big-endian bytes before applying the\n"
    "   original morph arithmetic; the normal bytes and all other fields stay\n"
    "   byte-wise. */\n"
    "static s16 sssvnx_sheep_be16_load(const u8 *p) {\n"
    "    const u16 raw = (u16)(((u16)p[0] << 8) | (u16)p[1]);\n"
    "    return (raw & 0x8000u) ? (s16)((s32)raw - 0x10000) : (s16)raw;\n"
    "}\n"
    "\n"
    "static void sssvnx_sheep_be16_store(u8 *p, s32 value) {\n"
    "    const u16 raw = (u16)((u32)value & 0xFFFFu);\n"
    "    p[0] = (u8)(raw >> 8);\n"
    "    p[1] = (u8)(raw & 0xFF);\n"
    "}\n"
    "\n"
    "static s16 sssvnx_sheep_phase(u8 temp_a3, s16 phase_timer) {\n"
    "    const u16 raw = (u16)(((u32)temp_a3 << 3) +\n"
    "                          ((u32)(u16)phase_timer << 3));\n"
    "    return (raw & 0x8000u) ? (s16)((s32)raw - 0x10000) : (s16)raw;\n"
    "}\n"
    "\n"
    "void func_803622DC_77398C(void) {\n"
    "    s16 temp_s0;\n"
    "    s16 temp_s1;\n"
    "    s16 temp_s2;\n"
    "    s16 temp_f6;\n"
    "\n"
    "    s16 i;\n"
    "\n"
    "    Vtx *vtx1;\n"
    "    Vtx *vtx2;\n"
    "\n"
    "    s16 new_var2;\n"
    "\n"
    "    static u16 D_803F2EF0;\n"
    "\n"
    "    if (D_803F2EF0 != gGameplayTick) {\n"
    "        D_803F2EF0 = gGameplayTick;\n"
    "\n"
    "        vtx1 = (Vtx*)(D_801D9EC4 + SEGMENT_OFFSET(D_04002F28_CA958));\n"
    "        vtx2 = (Vtx*)(D_801D9EC4 + SEGMENT_OFFSET(D_040029D0_CA400));\n"
    "\n"
    "        for (i = 0; i < 52; i++) {\n"
    "            const u8 *src = (const u8 *)&vtx1[i];\n"
    "            u8 *dst = (u8 *)&vtx2[i];\n"
    "            const s16 src_x = sssvnx_sheep_be16_load(src + 0);\n"
    "            const s16 src_y = sssvnx_sheep_be16_load(src + 2);\n"
    "            const s16 src_z = sssvnx_sheep_be16_load(src + 4);\n"
    "            u8 temp_a3 = (u8)((((u16)src_x) << 1) & 0xFF);\n"
    "            const s16 phase = sssvnx_sheep_phase(temp_a3, D_803D5540);\n"
    "\n"
    "            sssvnx_sheep_be16_store(dst + 0,\n"
    "                src_x + ((src_x * (SIN(phase) >> 7)) >> 0xC));\n"
    "            sssvnx_sheep_be16_store(dst + 2,\n"
    "                src_y + ((src_y * (SIN(phase) >> 7)) >> 0xC));\n"
    "            sssvnx_sheep_be16_store(dst + 4,\n"
    "                src_z + ((src_z * (SIN(phase) >> 7)) >> 0xC));\n"
    "\n"
    "            temp_s0 = vtx1[i].n.n[0];\n"
    "            temp_s1 = vtx1[i].n.n[1];\n"
    "            temp_s2 = vtx1[i].n.n[2];\n"
    "\n"
    "            temp_s0 += ((SIN(phase) >> 7) >> 2);\n"
    "            temp_s1 += ((COS(phase) >> 7) >> 2);\n"
    "            temp_s2 -= ((SIN(phase) >> 7) >> 2);\n"
    "\n"
    "            temp_f6 = sqrtf(SQ(temp_s0) + SQ(temp_s1) + SQ(temp_s2));\n"
    "\n"
    "            temp_s0 = (temp_s0 * 0x7F)  / temp_f6;\n"
    "            temp_s1 = (temp_s1 * 0x7F)  / temp_f6;\n"
    "            temp_s2 = (temp_s2 * 0x7F)  / temp_f6;\n"
    "\n"
    "            vtx2[i].n.n[0] = temp_s0;\n"
    "            vtx2[i].n.n[1] = temp_s1;\n"
    "            vtx2[i].n.n[2] = temp_s2;\n"
    "        }\n"
    "    }\n"
    "}\n"
)


def transform_sheep_morph_big_endian(text):
    """Keep the in-place sheep wool morph on big-endian gfxanim storage.

    Pinned sheep.c func_803622DC_77398C reads the template coordinates from
    raw big-endian gfxanim bytes through host-native `short` fields and writes
    the target coordinates back in host byte order. The display-list
    translator then byte-swaps the target a second time at G_VTX because
    gfxanim is registered as a big-endian range. Decode the template's three
    signed 16-bit coordinates from explicit big-endian bytes, apply the
    original arithmetic and SIN/COS phase behavior (with the original signed
    shifts represented without signed-overflow UB), and store the target
    coordinates back as big-endian bytes. Normals are independent signed
    bytes and keep the original arithmetic; flag, tc and alpha bytes remain
    untouched. The original tick guard and 52-vertex loop are preserved and
    the transform fails closed on missing, duplicate, drifted or partially
    transformed input.
    """
    ensure("sssvnx_sheep_be16_load(" not in text and
           "sssvnx_sheep_be16_store(" not in text and
           "sssvnx_sheep_phase(" not in text,
           "sheep morph endianness is already transformed")
    signature = "void func_803622DC_77398C(void) {"
    ensure(text.count(signature) == 1,
           "expected exactly one sheep morph definition, found %d" %
           text.count(signature))
    ensure(text.count("vtx1[i].n.ob[") == 7,
           "expected 7 pinned sheep template coordinate reads, found %d" %
           text.count("vtx1[i].n.ob["))
    ensure(text.count("vtx2[i].n.ob[") == 3,
           "expected 3 pinned sheep target coordinate writes, found %d" %
           text.count("vtx2[i].n.ob["))
    count = text.count(SHEEP_MORPH_ORIGINAL)
    ensure(count == 1,
           "expected exactly one pinned sheep morph body, found %d" % count)
    result = text.replace(SHEEP_MORPH_ORIGINAL, SHEEP_MORPH_TRANSFORMED, 1)
    ensure("vtx1[i].n.ob[" not in result and "vtx2[i].n.ob[" not in result,
           "sheep morph transform left host-endian coordinate accesses behind")
    ensure(result.count("sssvnx_sheep_be16_load(") == 4 and
           result.count("sssvnx_sheep_be16_store(") == 4 and
           result.count("sssvnx_sheep_phase(") == 2 and
           result.count("void func_803622DC_77398C(void) {") == 1,
           "sheep morph transform is partial or ambiguous")
    return result


def transform_dan_rig_modelview_balance(text):
    """Balance render_rig_instance_xlu's MODELVIEW stack for every variant.

    Pinned dan.c render_rig_instance_xlu() emits an extra middle-joint
    transform unconditionally and finishes with three MODELVIEW pops for four
    pushes (one unmatched push on every path, as also fixed independently in
    the reference PC port). Variant 4 (the DMA letters rig) is the only rig
    that needs the second middle-joint transform. Restore the paired push/pop
    contract: keep the second middle-joint push only for idx == 4 and return
    to the caller's MODELVIEW depth with two unconditional pops, one extra
    conditional variant-4 pop, and the final return pop. Every anchor is exact
    and fails closed on drift, duplication or already-transformed input.
    """
    ensure("if (idx == 4) {" not in text and
           "/* sssv-nx S47-V02: balanced MODELVIEW stack: two pops close the" not in text,
           "dan.c rig modelview balance is already transformed")
    ensure(text.count("void render_rig_instance_xlu(") == 1,
           "expected exactly one render_rig_instance_xlu definition")
    # mkst/sssv PR #170 moved the BUGFIX-only pop below the part-8 block.
    # Production keeps BUGFIX off; remove the superseded inactive pop so the
    # S47 balance transform below owns the single paired push/pop contract.
    bugfix_pop = re.compile(
        r"#ifdef BUGFIX\n    gSPPopMatrix\(gXluDL\+\+, G_MTX_MODELVIEW\);\n"
        r"#endif[ \t]*\n")
    text, bugfix_count = bugfix_pop.subn("", text)
    ensure(bugfix_count == 1,
           "dan.c expected one superseded BUGFIX pop block, found %d" % bugfix_count)
    old_middle = (
        "    if (arg7 != 2) {\n"
        "        append_rig_modelview_transform_xlu(\n"
        "            1,\n"
        "            gRigPoseStates[arg7][2].current.pos[0],\n"
        "            gRigPoseStates[arg7][2].current.pos[1],\n"
        "            gRigPoseStates[arg7][2].current.pos[2],\n"
        "            gRigPoseStates[arg7][2].current.rot[0],\n"
        "            gRigPoseStates[arg7][2].current.rot[1],\n"
        "            gRigPoseStates[arg7][2].current.rot[2]\n"
        "        );\n"
        "        gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][8]);\n"
        "        gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "    }\n"
        "    append_rig_modelview_transform_xlu(\n"
        "        1,\n"
        "        gRigPoseStates[arg7][1].current.pos[0],\n"
        "        gRigPoseStates[arg7][1].current.pos[1],\n"
        "        gRigPoseStates[arg7][1].current.pos[2],\n"
        "        gRigPoseStates[arg7][1].current.rot[0],\n"
        "        gRigPoseStates[arg7][1].current.rot[1],\n"
        "        gRigPoseStates[arg7][1].current.rot[2]\n"
        "    );\n"
        "\n"
        "    if (arg7 == 1) {"
    )
    new_middle = (
        "    if (arg7 != 2) {\n"
        "        append_rig_modelview_transform_xlu(\n"
        "            1,\n"
        "            gRigPoseStates[arg7][2].current.pos[0],\n"
        "            gRigPoseStates[arg7][2].current.pos[1],\n"
        "            gRigPoseStates[arg7][2].current.pos[2],\n"
        "            gRigPoseStates[arg7][2].current.rot[0],\n"
        "            gRigPoseStates[arg7][2].current.rot[1],\n"
        "            gRigPoseStates[arg7][2].current.rot[2]\n"
        "        );\n"
        "        gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][8]);\n"
        "        gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "    }\n"
        "    /* sssv-nx S47-V02: only variant 4 (DMA letters) needs the second\n"
        "       middle-joint transform; other rigs must not inherit it. */\n"
        "    if (idx == 4) {\n"
        "        append_rig_modelview_transform_xlu(\n"
        "            1,\n"
        "            gRigPoseStates[arg7][1].current.pos[0],\n"
        "            gRigPoseStates[arg7][1].current.pos[1],\n"
        "            gRigPoseStates[arg7][1].current.pos[2],\n"
        "            gRigPoseStates[arg7][1].current.rot[0],\n"
        "            gRigPoseStates[arg7][1].current.rot[1],\n"
        "            gRigPoseStates[arg7][1].current.rot[2]\n"
        "        );\n"
        "    }\n"
        "\n"
        "    if (arg7 == 1) {"
    )
    text = _replace_count(text, old_middle, new_middle, 1,
                          "dan.c render_rig_instance_xlu middle-joint stack")
    old_tail = (
        "    gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][9]);\n"
        "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "}\n"
    )
    new_tail = (
        "    gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][9]);\n"
        "    /* sssv-nx S47-V02: balanced MODELVIEW stack: two pops close the\n"
        "       part-7/part-9 chains, variant 4 closes its extra joint push,\n"
        "       and the final pop returns to the caller's stack depth. */\n"
        "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "    if (idx == 4) {\n"
        "        gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "    }\n"
        "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
        "}\n"
    )
    text = _replace_count(text, old_tail, new_tail, 1,
                          "dan.c render_rig_instance_xlu stack return pops")
    ensure(text.count("if (idx == 4) {") == 2,
           "dan.c rig modelview transform is partial or ambiguous")
    return text


def transform_world_cell_state_barrier(text):
    """Re-emit canonical world render state before gXluDL and both cell passes.

    Pinned overlay2_6A6500.c displays the translucent gXluDL list after the
    opaque list, then emits the geometry-only world-cell opaque and translucent
    passes without a state barrier. Any modelview/projection state left by the
    opaque or translucent objects (including rig draws) therefore leaks into
    the world cells. Emit setup_frame_render_state(gDisplayListContext,
    &gMainDL) immediately before the gXluDL display and before each world-cell
    pass. Exact anchors fail closed on drift, duplication or already transformed
    input.
    """
    barrier = "setup_frame_render_state(gDisplayListContext, &gMainDL);"
    ensure(text.count(barrier) == 1,
           "overlay2_6A6500.c expected one frame-start world state setup, found %d" %
           text.count(barrier))
    anchors = (
        ("        gSPDisplayList(gMainDL++, &gDisplayListContext->gXluDL);",
         "gXluDL world state barrier"),
        ("            draw_visible_world_cell_opaque_pass(gDisplayListContext);",
         "opaque world cell state barrier"),
        ("        draw_visible_world_cell_translucent_pass(gDisplayListContext);",
         "translucent world cell state barrier"),
    )
    for anchor, label in anchors:
        ensure(text.count(anchor) == 1,
               "overlay2_6A6500.c expected exactly one %s anchor, found %d" %
               (label, text.count(anchor)))
        indent = anchor[:len(anchor) - len(anchor.lstrip(" "))]
        marker = ("/* sssv-nx S50 world-state barrier: restore canonical "
                  "projection/MODELVIEW before %s */\n" % label)
        replacement = (indent + marker + indent + barrier + "\n" + anchor)
        text = text.replace(anchor, replacement, 1)
    ensure(text.count(barrier) == 4,
           "overlay2_6A6500.c world state barrier transform is ambiguous")
    return text


def transform_overlay2_6ae5a0_kseg_pointers(text):
    """Remove the KSEG0 bias on the dynamic billboard I8 texture host pointer.

    Pinned overlay2_6AE5A0.c render_dynamic_texture_billboards (category 48)
    hard-codes ``+ 0x80000000`` on the LP64 host symbol
    ``img_D_0103ECB0_78580_i8__png`` instead of using the staged
    OS_PHYSICAL_TO_K0 identity macro used by the neighboring statements. The
    bogus 36-bit value was interned by the token registry and later dereferenced
    by Fast3D's OTR signature guard. Mirror the
    neighboring style so the full-width host pointer is tokenized correctly.
    Require the exact pinned statement once and no surviving 0x80000000.
    """
    old = (
        "                    gDPSetTextureImage(gLayer0DL++, G_IM_FMT_I, "
        "G_IM_SIZ_8b, 32, (void *) ((img_D_0103ECB0_78580_i8__png + "
        "(((loaded_texture_2 + (D_803D2E00 >> 1)) << 0xA) - 0xC000)) + "
        "0x80000000));"
    )
    new = (
        "                    gDPSetTextureImage(gLayer0DL++, G_IM_FMT_I, "
        "G_IM_SIZ_8b, 32, OS_PHYSICAL_TO_K0("
        "img_D_0103ECB0_78580_i8__png + (((loaded_texture_2 + "
        "(D_803D2E00 >> 1)) << 0xA) - 0xC000)));"
    )
    text = _replace_count(text, old, new, 1,
                          "overlay2_6AE5A0 billboard texture pointer")
    ensure(re.search(r"0x80000000", text, re.IGNORECASE) is None,
           "overlay2_6AE5A0.c still contains a KSEG0 pointer bias after staging")
    ensure(text.count("OS_PHYSICAL_TO_K0(") == 3,
           "overlay2_6AE5A0.c texture host-pointer statements drifted")
    return text


def insert_after_once(text, anchor, code, label):
    return _replace_count(text, anchor, anchor + code, 1, label)


def insert_before_once(text, anchor, code, label):
    return _replace_count(text, anchor, code + anchor, 1, label)


def _guest_diag_include(text, label):
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    return _replace_count(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n'
        '#if %s\n'
        '#include "sssvnx_guest_diag.h"\n'
        '#endif\n' % guard,
        1,
        label + " guest diagnostic include",
    )


def transform_overlay2_script_diag(text):
    """Instrument the staged Overlay-2 script interpreter and progress writes.

    Diagnostic-only; every injected call is under SSSVNX_NATIVE_DIAGNOSTIC.
    Captures entity identity/type, command index, command type, raw command
    payload words (opcode/relevant operands), iteration count and a per-loop
    ordinal. Exact anchors fail closed on pinned drift.
    """
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "overlay2_725D10.c")
    text = _replace_count(
        text,
        "    case ST_SET_LEVEL_PROGRESS:\n"
        "        gLevelProgress = arg2;\n"
        "        break;\n",
        "    case ST_SET_LEVEL_PROGRESS:\n"
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_PROGRESS, 0u,\n"
        "            (unsigned long long)(unsigned int)arg2,\n"
        "            1, (long long)arg1, (long long)arg2,\n"
        "            (long long)gLevelProgress, 0, 0, 0, 0);\n"
        "#endif\n"
        "        gLevelProgress = arg2;\n"
        "        break;\n" % guard,
        1,
        "overlay2 script progress write diagnostic",
    )
    text = _replace_count(
        text,
        "void run_entity_script(Entity *arg0) {\n"
        "    s8 temp_v0;\n",
        "void run_entity_script(Entity *arg0) {\n"
        "    s8 temp_v0;\n"
        "#if %s\n"
        "    unsigned long long sssvDiagScriptStep = 0ull;\n"
        "    sssv_native_diag_guest_checkpoint(\n"
        "        SSSV_DIAG_STAGE_GUEST_SCRIPT, 1u, 0ull,\n"
        "        sssv_diag_ptr(arg0),\n"
        "        (long long)(arg0->unk16C != NULL ? arg0->unk16C->objectType : -1),\n"
        "        (long long)arg0->commands.unk19C.count,\n"
        "        (long long)arg0->commands.unk19C.payload.type,\n"
        "        sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd),\n"
        "        sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd + 4),\n"
        "        (long long)(arg0->commands.unk1A8 != NULL ?\n"
        "            (long long)(((uintptr_t)arg0->commands.unk1A8 -\n"
        "                         (uintptr_t)D_803E4D40) / sizeof(CmdWrapper)) : -1),\n"
        "        (long long)(arg0->commands.unk1A8 != NULL));\n"
        "#endif\n" % guard,
        1,
        "overlay2 run_entity_script entry diagnostic",
    )
    text = _replace_count(
        text,
        "    do {\n"
        "        // get_next_command?\n"
        "        temp_v0 = execute_entity_command(arg0);\n",
        "    do {\n"
        "        // get_next_command?\n"
        "#if %s\n"
        "        ++sssvDiagScriptStep;\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_SCRIPT, 0u, sssvDiagScriptStep,\n"
        "            sssv_diag_ptr(arg0),\n"
        "            (long long)(arg0->unk16C != NULL ? arg0->unk16C->objectType : -1),\n"
        "            (long long)arg0->commands.unk19C.count,\n"
        "            (long long)arg0->commands.unk19C.payload.type,\n"
        "            sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd),\n"
        "            sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd + 4),\n"
        "            (long long)(arg0->commands.unk1A8 != NULL ?\n"
        "                (long long)(((uintptr_t)arg0->commands.unk1A8 -\n"
        "                             (uintptr_t)D_803E4D40) / sizeof(CmdWrapper)) : -1),\n"
        "            (long long)(arg0->commands.unk1A8 != NULL));\n"
        "#endif\n"
        "        temp_v0 = execute_entity_command(arg0);\n" % guard,
        1,
        "overlay2 run_entity_script loop diagnostic",
    )
    text = _replace_count(
        text,
        "    } while (temp_v0 == 69);\n"
        "}\n",
        "    } while (temp_v0 == 69);\n"
        "#if %s\n"
        "    sssv_native_diag_guest_checkpoint(\n"
        "        SSSV_DIAG_STAGE_GUEST_SCRIPT, 2u, sssvDiagScriptStep,\n"
        "        sssv_diag_ptr(arg0),\n"
        "        (long long)(arg0->unk16C != NULL ? arg0->unk16C->objectType : -1),\n"
        "        (long long)arg0->commands.unk19C.count,\n"
        "        (long long)arg0->commands.unk19C.payload.type,\n"
        "        sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd),\n"
        "        sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd + 4),\n"
        "        (long long)(arg0->commands.unk1A8 != NULL ?\n"
        "            (long long)(((uintptr_t)arg0->commands.unk1A8 -\n"
        "                         (uintptr_t)D_803E4D40) / sizeof(CmdWrapper)) : -1),\n"
        "        (long long)(arg0->commands.unk1A8 != NULL));\n"
        "#endif\n"
        "}\n" % guard,
        1,
        "overlay2 run_entity_script return diagnostic",
    )
    return text


def transform_animal_update_diag(text):
    """Instrument the staged Overlay-2 animal update loop (diagnostic only)."""
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "overlay2_6D9AF0.c")
    text = _replace_count(
        text,
        "void func_802C8878_6D9F28(void) {\n"
        "    u16 i;\n"
        "    Animal *a;\n",
        "void func_802C8878_6D9F28(void) {\n"
        "    u16 i;\n"
        "    Animal *a;\n"
        "#if %s\n"
        "    unsigned long long sssvDiagAnimalIter = 0ull;\n"
        "#endif\n" % guard,
        1,
        "animal update diagnostic counter",
    )
    text = _replace_count(
        text,
        "    for (i = 0; i < gNumAnimalsInLevel; i++) {\n"
        "        if ((gAnimalState.animals[i].animal != NULL) &&\n",
        "    for (i = 0; i < gNumAnimalsInLevel; i++) {\n"
        "#if %s\n"
        "        {\n"
        "            Animal2 *sssvDiagSlot = &gAnimalState.animals[i];\n"
        "            long long sssvDiagType = sssvDiagSlot->unk0 != NULL ?\n"
        "                (long long)sssvDiagSlot->unk0->animalType : -1;\n"
        "            long long sssvDiagMode = sssvDiagSlot->animal != NULL ?\n"
        "                (long long)sssvDiagSlot->animal->movementMode : -1;\n"
        "            long long sssvDiagUnk4A = sssvDiagSlot->animal != NULL ?\n"
        "                (long long)sssvDiagSlot->animal->unk4A : -1;\n"
        "            sssv_native_diag_guest_checkpoint(\n"
        "                SSSV_DIAG_STAGE_GUEST_ENTITY, 0u, sssvDiagAnimalIter++,\n"
        "                1, (long long)i, (long long)gNumAnimalsInLevel,\n"
        "                sssv_diag_ptr(sssvDiagSlot->animal), sssvDiagType,\n"
        "                sssvDiagMode, sssvDiagUnk4A, 0);\n"
        "        }\n"
        "#endif\n"
        "        if ((gAnimalState.animals[i].animal != NULL) &&\n" % guard,
        1,
        "animal update loop head diagnostic",
    )
    text = _replace_count(
        text,
        "                    // check animal health, update score etc\n"
        "                    func_80328520_739BD0();\n",
        "#if %s\n"
        "                    sssv_native_diag_guest_checkpoint(\n"
        "                        SSSV_DIAG_STAGE_GUEST_ENTITY, 0u, sssvDiagAnimalIter,\n"
        "                        2, (long long)i, (long long)gNumAnimalsInLevel,\n"
        "                        sssv_diag_ptr(gAnimalState.animals[i].animal),\n"
        "                        0, 0, 0, 0);\n"
        "#endif\n"
        "                    // check animal health, update score etc\n"
        "                    func_80328520_739BD0();\n" % guard,
        1,
        "animal update script-kill check diagnostic",
    )
    text = _replace_count(
        text,
        "                switch (gAnimalState.animals[i].unk0->animalType) {\n",
        "#if %s\n"
        "                sssv_native_diag_guest_checkpoint(\n"
        "                    SSSV_DIAG_STAGE_GUEST_ENTITY, 0u, sssvDiagAnimalIter,\n"
        "                    3, (long long)i, (long long)gNumAnimalsInLevel,\n"
        "                    sssv_diag_ptr(gAnimalState.animals[i].animal),\n"
        "                    (long long)gAnimalState.animals[i].unk0->animalType,\n"
        "                    0, 0, 0);\n"
        "#endif\n"
        "                switch (gAnimalState.animals[i].unk0->animalType) {\n" % guard,
        1,
        "animal update behavior-switch diagnostic",
    )
    text = _replace_count(
        text,
        "                update_entity_collision_grid((Entity*)D_803D5530);\n",
        "#if %s\n"
        "                sssv_native_diag_guest_checkpoint(\n"
        "                    SSSV_DIAG_STAGE_GUEST_ENTITY, 0u, sssvDiagAnimalIter,\n"
        "                    4, (long long)i, (long long)gNumAnimalsInLevel,\n"
        "                    sssv_diag_ptr(gAnimalState.animals[i].animal),\n"
        "                    0, 0, 0, 0);\n"
        "#endif\n"
        "                update_entity_collision_grid((Entity*)D_803D5530);\n" % guard,
        1,
        "animal update collision-grid diagnostic",
    )
    return text


def transform_collist2_diag(text):
    """Instrument the staged Overlay-2 collision update list traversal."""
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "sssv/collist2.c")
    text = _replace_count(
        text,
        "void func_802DA7F0_6EBEA0(void) {\n"
        "    void (*func)(void *);\n"
        "    Entity *e;\n"
        "    Entity *tmp;\n",
        "void func_802DA7F0_6EBEA0(void) {\n"
        "    void (*func)(void *);\n"
        "    Entity *e;\n"
        "    Entity *tmp;\n"
        "#if %s\n"
        "    unsigned long long sssvDiagCollIter = 0ull;\n"
        "#endif\n" % guard,
        1,
        "collist2 diagnostic counter",
    )
    for list_id, anchor in (
        (1, "    e = D_803DA2F0;\n    while (e != NULL) {\n"),
        (2, "    e = D_803DA2F4;\n    while (e != NULL) {\n"),
    ):
        marker = (
            anchor
            + "#if %s\n" % guard
            + "        ++sssvDiagCollIter;\n"
            + "        sssv_native_diag_guest_checkpoint(\n"
            + "            SSSV_DIAG_STAGE_GUEST_COLLISION, 0u, sssvDiagCollIter,\n"
            + "            %d, (long long)e->collisionUpdateListId,\n" % list_id
            + "            sssv_diag_ptr(e),\n"
            + "            (long long)(e->unk16C != NULL ? e->unk16C->objectType : -1),\n"
            + "            (long long)(e->unk16C != NULL && e->unk16C->updateCallback != NULL ? 1 : 0),\n"
            + "            (long long)e->unk26C,\n"
            + "            (long long)(e->commands.unk1A8 != NULL),\n"
            + "            (long long)e->commands.unk19C.count);\n"
            + "#endif\n"
        )
        text = _replace_count(text, anchor, marker, 1,
                              "collist2 list %d head diagnostic" % list_id)
    text = _replace_count(
        text,
        "        func_802FB270_70C920(e);\n",
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_COLLISION, 0u, sssvDiagCollIter,\n"
        "            3, (long long)e->collisionUpdateListId, sssv_diag_ptr(e),\n"
        "            (long long)(e->unk16C != NULL ? e->unk16C->objectType : -1),\n"
        "            (long long)(e->commands.unk1A8 != NULL),\n"
        "            (long long)e->commands.unk19C.count, 0, 0);\n"
        "#endif\n"
        "        func_802FB270_70C920(e);\n" % guard,
        2,
        "collist2 entity update call diagnostic",
    )
    return text


def transform_collision_diag(text):
    """Instrument the staged Overlay-2 collision pair traversal."""
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "sssv/collision.c")
    old = (
        "    s32 var_s3;\n"
        "    s32 var_s4;\n"
        "\n"
        "    for (i = 0; i < 40; i++) {\n"
        "        for (sp130 = gCollisionGridHeads[i].next; sp130 != NULL; sp130 = sp130->next) {\n"
        "            for (sp12C = sp130->next; sp12C != NULL; sp12C = sp12C->next) {\n"
    )
    new = (
        "    s32 var_s3;\n"
        "    s32 var_s4;\n"
        "#if %s\n"
        "    unsigned long long sssvDiagCollisionIter = 0ull;\n"
        "#endif\n"
        "\n"
        "    for (i = 0; i < 40; i++) {\n"
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_COLLISION, 0u, sssvDiagCollisionIter,\n"
        "            10, (long long)i, 0, 0, 0, 0, 0, 0);\n"
        "#endif\n"
        "        for (sp130 = gCollisionGridHeads[i].next; sp130 != NULL; sp130 = sp130->next) {\n"
        "#if %s\n"
        "            ++sssvDiagCollisionIter;\n"
        "            sssv_native_diag_guest_checkpoint(\n"
        "                SSSV_DIAG_STAGE_GUEST_COLLISION, 0u, sssvDiagCollisionIter,\n"
        "                11, (long long)i, sssv_diag_ptr(sp130),\n"
        "                sssv_diag_ptr(sp130->animal),\n"
        "                (long long)(sp130->animal != NULL && sp130->animal->unk16C != NULL ? sp130->animal->unk16C->objectType : -1),\n"
        "                0, 0, 0);\n"
        "#endif\n"
        "            for (sp12C = sp130->next; sp12C != NULL; sp12C = sp12C->next) {\n"
        "#if %s\n"
        "                if (sssvDiagCollisionIter <= 512ull || (sssvDiagCollisionIter & 63ull) == 0ull) {\n"
        "                    sssv_native_diag_guest_checkpoint(\n"
        "                        SSSV_DIAG_STAGE_GUEST_COLLISION, 0u, sssvDiagCollisionIter,\n"
        "                        12, (long long)i, sssv_diag_ptr(sp130),\n"
        "                        sssv_diag_ptr(sp12C),\n"
        "                        (long long)(sp12C->animal != NULL && sp12C->animal->unk16C != NULL ? sp12C->animal->unk16C->objectType : -1),\n"
        "                        0, 0, 0);\n"
        "                }\n"
        "                ++sssvDiagCollisionIter;\n"
        "#endif\n" % (guard, guard, guard, guard)
    )
    return _replace_count(text, old, new, 1, "collision pair traversal diagnostic")


def transform_particle_diag(text):
    """Instrument staged Overlay-2 particle update/render loops."""
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "overlay2_6DCA10.c")
    text = _replace_count(
        text,
        "    for (sp7E2 = 0; sp7E2 < 0xFF; sp7E2++) {\n"
        "\n"
        "        if (var_s1->unk36 != 0) {\n",
        "    for (sp7E2 = 0; sp7E2 < 0xFF; sp7E2++) {\n"
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_PARTICLE, 0u, sp7E2,\n"
        "            1, (long long)sp7E2, sssv_diag_ptr(var_s1),\n"
        "            (long long)var_s1->unk18, (long long)var_s1->unk36,\n"
        "            (long long)var_s1->id, (long long)D_803D6120.used, 0);\n"
        "#endif\n"
        "\n"
        "        if (var_s1->unk36 != 0) {\n" % guard,
        1,
        "particle draw loop diagnostic",
    )
    text = _replace_count(
        text,
        "    s16 i;\n"
        "\n"
        "    advance_random_seed();\n",
        "    s16 i;\n"
        "#if %s\n"
        "    sssv_native_diag_guest_checkpoint(\n"
        "        SSSV_DIAG_STAGE_GUEST_PARTICLE, 1u, 0ull,\n"
        "        0, (long long)D_803F2D50.unk1C, (long long)D_803F2D50.unk1E,\n"
        "        (long long)D_803D6120.used, 0, 0, 0, 0);\n"
        "#endif\n"
        "\n"
        "    advance_random_seed();\n" % guard,
        1,
        "particle update entry diagnostic",
    )
    text = _replace_count(
        text,
        "        for (i = 0; i < D_803F2D50.unk1C; i++) {\n"
        "            // get camera location? get viewport?\n",
        "        for (i = 0; i < D_803F2D50.unk1C; i++) {\n"
        "#if %s\n"
        "            sssv_native_diag_guest_checkpoint(\n"
        "                SSSV_DIAG_STAGE_GUEST_PARTICLE, 0u, (unsigned long long)i,\n"
        "                2, (long long)i, (long long)D_803F2D50.unk1C,\n"
        "                (long long)D_803F2D50.unk1E, 0, 0, 0, 0);\n"
        "#endif\n"
        "            // get camera location? get viewport?\n" % guard,
        1,
        "particle update loop A diagnostic",
    )
    text = _replace_count(
        text,
        "        for (i = 0; i < D_803F2D50.unk1E; i++) {\n"
        "            func_80343720_754DD0(&sp7A, &sp78, &sp76);\n",
        "        for (i = 0; i < D_803F2D50.unk1E; i++) {\n"
        "#if %s\n"
        "            sssv_native_diag_guest_checkpoint(\n"
        "                SSSV_DIAG_STAGE_GUEST_PARTICLE, 0u, (unsigned long long)i,\n"
        "                3, (long long)i, (long long)D_803F2D50.unk1C,\n"
        "                (long long)D_803F2D50.unk1E, 0, 0, 0, 0);\n"
        "#endif\n"
        "            func_80343720_754DD0(&sp7A, &sp78, &sp76);\n" % guard,
        1,
        "particle update loop B diagnostic",
    )
    text = _replace_count(
        text,
        "    while ((D_803D6120.particles[D_803D6120.used].unk1A == 1) || ((D_803D6120.particles[D_803D6120.used].unk38 & 2) && (D_803D6120.particles[D_803D6120.used].unk18 != 0))) {\n"
        "        D_803D6120.used++;\n",
        "    while ((D_803D6120.particles[D_803D6120.used].unk1A == 1) || ((D_803D6120.particles[D_803D6120.used].unk38 & 2) && (D_803D6120.particles[D_803D6120.used].unk18 != 0))) {\n"
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_PARTICLE, 0u,\n"
        "            (unsigned long long)D_803D6120.used,\n"
        "            4, (long long)id, (long long)D_803D6120.used,\n"
        "            (long long)D_803D6120.particles[D_803D6120.used].unk1A,\n"
        "            (long long)D_803D6120.particles[D_803D6120.used].unk38,\n"
        "            0, 0, 0);\n"
        "#endif\n"
        "        D_803D6120.used++;\n" % guard,
        2,
        "particle slot spin diagnostic",
    )
    return text


def transform_707310_diag(text):
    """Instrument script execution from the staged entity update seam."""
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "overlay2_707310.c")
    text = _replace_count(
        text,
        "    if (arg0->commands.unk1A8 != NULL) {\n"
        "        run_entity_script(arg0);\n"
        "    }\n",
        "    if (arg0->commands.unk1A8 != NULL) {\n"
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_ENTITY, 1u, 0ull,\n"
        "            sssv_diag_ptr(arg0),\n"
        "            (long long)(arg0->unk16C != NULL ? arg0->unk16C->objectType : -1),\n"
        "            (long long)arg0->commands.unk19C.count,\n"
        "            (long long)arg0->commands.unk19C.payload.type,\n"
        "            sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd),\n"
        "            sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd + 4),\n"
        "            0, 0);\n"
        "#endif\n"
        "        run_entity_script(arg0);\n"
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_ENTITY, 2u, 0ull,\n"
        "            sssv_diag_ptr(arg0),\n"
        "            (long long)(arg0->unk16C != NULL ? arg0->unk16C->objectType : -1),\n"
        "            (long long)arg0->commands.unk19C.count,\n"
        "            (long long)arg0->commands.unk19C.payload.type,\n"
        "            sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd),\n"
        "            sssv_diag_u32le((const unsigned char *)&arg0->commands.unk19C.payload.cmd + 4),\n"
        "            0, 0);\n"
        "#endif\n"
        "    }\n" % (guard, guard),
        1,
        "707310 entity script seam diagnostic",
    )
    text = _replace_count(
        text,
        "            load_commands_into_object(arg0, &D_803E4D40[arg0->cmdIndex - 1], 0);\n"
        "            run_entity_script(arg0);\n",
        "#if %s\n"
        "            sssv_native_diag_guest_checkpoint(\n"
        "                SSSV_DIAG_STAGE_GUEST_ENTITY, 1u, 0ull,\n"
        "                sssv_diag_ptr(arg0),\n"
        "                (long long)(arg0->unk16C != NULL ? arg0->unk16C->objectType : -1),\n"
        "                (long long)arg0->cmdIndex, 0, 0, 0, 0, 0);\n"
        "#endif\n"
        "            load_commands_into_object(arg0, &D_803E4D40[arg0->cmdIndex - 1], 0);\n"
        "            run_entity_script(arg0);\n"
        "#if %s\n"
        "            sssv_native_diag_guest_checkpoint(\n"
        "                SSSV_DIAG_STAGE_GUEST_ENTITY, 2u, 0ull,\n"
        "                sssv_diag_ptr(arg0),\n"
        "                (long long)(arg0->unk16C != NULL ? arg0->unk16C->objectType : -1),\n"
        "                (long long)arg0->commands.unk19C.count,\n"
        "                (long long)arg0->commands.unk19C.payload.type,\n"
        "                0, 0, 0, 0);\n"
        "#endif\n" % (guard, guard),
        1,
        "707310 run_commands script diagnostic",
    )
    return text


def transform_world_build_diag(text):
    """Instrument the staged world-cell display-list builder (diagnostic only).

    Reports per-cell and final opaque/translucent display-list word offsets so
    an overflow of D_80205470[6000] or D_80225650[2000] or a missing cell build
    is visible in the last-stage snapshot. No game state is modified.
    """
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "overlay2_7558F0.c")
    cell_old = (
        "            gSPEndDisplayList(opaqueDL++);\n"
        "            gSPEndDisplayList(translucentDL++);\n"
        "        }\n"
        "        D_803F2CA4++;\n"
    )
    cell_new = (
        "            gSPEndDisplayList(opaqueDL++);\n"
        "            gSPEndDisplayList(translucentDL++);\n"
        "#if %s\n"
        "            sssv_native_diag_guest_checkpoint(\n"
        "                SSSV_DIAG_STAGE_GUEST_WORLD, 0u, 0ull,\n"
        "                2, (long long)D_803F2CA2, (long long)D_803F2CA4,\n"
        "                (long long)(opaqueDL - &D_80205470[0]),\n"
        "                (long long)(translucentDL - &D_80225650[0]),\n"
        "                (long long)D_803F2CA6, 0, 0);\n"
        "#endif\n"
        "        }\n"
        "        D_803F2CA4++;\n" % guard
    )
    text = _replace_count(text, cell_old, cell_new, 1,
                          "world cell build per-cell diagnostic")
    end_old = (
        "    gSPEndDisplayList(opaqueDL++);\n"
        "    gSPEndDisplayList(translucentDL++);\n"
        "}\n"
        "\n"
        "void func_803458B8_756F68"
    )
    end_new = (
        "    gSPEndDisplayList(opaqueDL++);\n"
        "    gSPEndDisplayList(translucentDL++);\n"
        "#if %s\n"
        "    sssv_native_diag_guest_checkpoint(\n"
        "        SSSV_DIAG_STAGE_GUEST_WORLD, 0u, 0ull,\n"
        "        1,\n"
        "        (long long)(opaqueDL - &D_80205470[0]), 6000ll,\n"
        "        (long long)(translucentDL - &D_80225650[0]), 2000ll,\n"
        "        (long long)D_803F2CA6, 0, 0);\n"
        "#endif\n"
        "}\n"
        "\n"
        "void func_803458B8_756F68" % guard
    )
    return _replace_count(text, end_old, end_new, 1,
                          "world cell build summary diagnostic")


def transform_world_cell_pass_diag(text):
    """Instrument the staged world-cell visibility/queue/render passes.

    Diagnostic only; reports the camera visibility mask, eye position, queue
    length and emitted opaque/translucent cell counts every frame through the
    guest world checkpoint stage. No game state is modified.
    """
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _guest_diag_include(text, "overlay2_6AB090.c")
    text = _replace_count(
        text,
        "void draw_visible_world_cell_opaque_pass(DisplayList *arg0) {\n"
        "    gDPSetTextureImage",
        "void draw_visible_world_cell_opaque_pass(DisplayList *arg0) {\n"
        "#if %s\n"
        "    unsigned int sssvDiagOpaqueEmitted = 0u;\n"
        "#endif\n"
        "    gDPSetTextureImage" % guard,
        1,
        "world cell opaque pass diagnostic counter",
    )
    build_call = (
        "    build_visible_world_cell_queue(gCameras[gCameraId].eyeX, "
        "gCameras[gCameraId].eyeZ, gCameras[gCameraId].eyeY);\n"
    )
    text = _replace_count(
        text,
        build_call,
        build_call +
        "#if %s\n"
        "    sssv_native_diag_guest_checkpoint(\n"
        "        SSSV_DIAG_STAGE_GUEST_WORLD, 0u, 0ull,\n"
        "        3, (long long)D_803A0500_7B1BB0,\n"
        "        (long long)((gCameraVisibilityMask[0] & 0xF) |\n"
        "                    ((gCameraVisibilityMask[1] & 0xF) << 4) |\n"
        "                    ((gCameraVisibilityMask[2] & 0xF) << 8) |\n"
        "                    ((gCameraVisibilityMask[3] & 0xF) << 12) |\n"
        "                    ((gCameraVisibilityMask[4] & 0xF) << 16) |\n"
        "                    ((gCameraVisibilityMask[5] & 0xF) << 20)),\n"
        "        (long long)gCameras[gCameraId].eyeX,\n"
        "        (long long)gCameras[gCameraId].eyeZ,\n"
        "        (long long)gCameras[gCameraId].eyeY,\n"
        "        (long long)(((int)gCameraId << 8) | (int)gCameraUiState),\n"
        "        (long long)D_803F6468);\n"
        "#endif\n" % guard,
        1,
        "world cell queue visibility diagnostic",
    )
    opaque_loop = (
        "    for (D_803A0500_7B1BB0 = 0; "
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start != 99; "
        "D_803A0500_7B1BB0++) {\n"
        "        gSPDisplayList(gMainDL++, "
        "gWorldCellOpaqueDisplayLists[gVisibleWorldCellQueue[D_803A0500_7B1BB0].start]"
        "[gVisibleWorldCellQueue[D_803A0500_7B1BB0].end]);\n"
        "    }\n"
    )
    opaque_new = (
        "    for (D_803A0500_7B1BB0 = 0; "
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start != 99; "
        "D_803A0500_7B1BB0++) {\n"
        "        gSPDisplayList(gMainDL++, "
        "gWorldCellOpaqueDisplayLists[gVisibleWorldCellQueue[D_803A0500_7B1BB0].start]"
        "[gVisibleWorldCellQueue[D_803A0500_7B1BB0].end]);\n"
        "#if %s\n"
        "        sssvDiagOpaqueEmitted++;\n"
        "#endif\n"
        "    }\n"
        "#if %s\n"
        "    sssv_native_diag_guest_checkpoint(\n"
        "        SSSV_DIAG_STAGE_GUEST_WORLD, 0u, 0ull,\n"
        "        4, (long long)D_803A0500_7B1BB0,\n"
        "        (long long)sssvDiagOpaqueEmitted,\n"
        "        (long long)gCameraUiState, (long long)D_803F6468,\n"
        "        0, 0, 0);\n"
        "#endif\n" % (guard, guard)
    )
    text = _replace_count(text, opaque_loop, opaque_new, 1,
                          "world cell opaque pass emission diagnostic")
    text = _replace_count(
        text,
        "void draw_visible_world_cell_translucent_pass(DisplayList *arg0) {\n"
        "    s32 pad2[2] UNUSED;",
        "void draw_visible_world_cell_translucent_pass(DisplayList *arg0) {\n"
        "#if %s\n"
        "    unsigned int sssvDiagXluEmitted = 0u;\n"
        "#endif\n"
        "    s32 pad2[2] UNUSED;" % guard,
        1,
        "world cell translucent pass diagnostic counter",
    )
    xlu_loop = (
        "        for (D_803A0500_7B1BB0 = 0; "
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start != 99; "
        "D_803A0500_7B1BB0++) {\n"
        "            if (gWorldCellTranslucentEnabled["
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start]"
        "[gVisibleWorldCellQueue[D_803A0500_7B1BB0].end] == 1) {\n"
        "                gSPDisplayList(gMainDL++, "
        "gWorldCellTranslucentDisplayLists["
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start]"
        "[gVisibleWorldCellQueue[D_803A0500_7B1BB0].end]);\n"
        "            }\n"
        "        }\n"
        "    }\n"
    )
    xlu_new = (
        "        for (D_803A0500_7B1BB0 = 0; "
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start != 99; "
        "D_803A0500_7B1BB0++) {\n"
        "            if (gWorldCellTranslucentEnabled["
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start]"
        "[gVisibleWorldCellQueue[D_803A0500_7B1BB0].end] == 1) {\n"
        "                gSPDisplayList(gMainDL++, "
        "gWorldCellTranslucentDisplayLists["
        "gVisibleWorldCellQueue[D_803A0500_7B1BB0].start]"
        "[gVisibleWorldCellQueue[D_803A0500_7B1BB0].end]);\n"
        "#if %s\n"
        "                sssvDiagXluEmitted++;\n"
        "#endif\n"
        "            }\n"
        "        }\n"
        "#if %s\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_WORLD, 0u, 0ull,\n"
        "            5, (long long)D_803A0500_7B1BB0,\n"
        "            (long long)sssvDiagXluEmitted, 0, 0, 0, 0, 0);\n"
        "#endif\n"
        "    }\n" % (guard, guard)
    )
    return _replace_count(text, xlu_loop, xlu_new, 1,
                          "world cell translucent pass emission diagnostic")


def transform_overlay2_frame_diag(text):
    """Inject diagnostics-only frame/reload markers into the Overlay 2 callee.

    Earlier instrumentation bracketed only the first callee entry/init return;
    this version additionally brackets the exact reload branch (pinned lines 295-304:
    load_data_section -> load_level_texture_data -> load_water_texture ->
    state clear -> optional set_tv_mode_widescreen), re-arms the overlay-2 GFX
    job tracker at reload entry, and adds a frame ordinal/exit marker. Every
    marker is guarded by SSSVNX_NATIVE_DIAGNOSTIC; production staging does not
    call this transform at all. Exact anchors fail closed on pinned drift.
    """
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _replace_count(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n\n'
        '#if %s\n'
        'extern void sssv_native_gfx_diag_overlay2_arm(void);\n'
        'extern void sssv_native_diag_guest_state(unsigned int source, unsigned int event,\n'
        '                                           unsigned int frame, int level,\n'
        '                                           int overlay_state, int overlay_id,\n'
        '                                           int e98, int c0426, int c042a,\n'
        '                                           int init_state, int input_mode,\n'
        '                                           int attract, int level_progress);\n'
        '#endif\n' % guard,
        1,
        "overlay2 diagnostic arm declaration",
    )
    text = _replace_count(
        text,
        "void func_80294E50_6A6500(void) {\n    s16 width;\n",
        "void func_80294E50_6A6500(void) {\n    s16 width;\n\n"
        "#if %s\n"
        "    static unsigned int sssvDiagOverlay2FrameCounter = 0;\n"
        "    unsigned int sssvDiagOverlay2Frame = 0;\n"
        "    int sssvDiagOverlay2Reloaded = 0;\n"
        "    sssvDiagOverlay2Frame = ++sssvDiagOverlay2FrameCounter;\n"
        "    sssv_native_diag_guest_state(1u, 0u, sssvDiagOverlay2Frame,\n"
        "        (int)gGameState.level, (int)gOverlayState, (int)D_80152E90,\n"
        "        (int)D_80152E98, (int)D_803C0426, (int)D_803C042A,\n"
        "        (int)gInitialisationState, (int)gInputMode,\n"
        "        (int)gAttractModeState, (int)gLevelProgress);\n"
        "    {\n"
        "        static int sssvDiagOverlay2EnterLogged = 0;\n"
        "        if (!sssvDiagOverlay2EnterLogged) {\n"
        "            sssvDiagOverlay2EnterLogged = 1;\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 callee_enter\\n\");\n"
        "            sssv_native_gfx_diag_overlay2_arm();\n"
        "        }\n"
        "    }\n"
        "#endif\n" % guard,
        1,
        "overlay2 callee enter diagnostic",
    )
    text = _replace_count(
        text,
        "    if (D_80152E98 == 1) {\n"
        "        func_8038FD74_7A1424();\n"
        "        D_80152E98 = 0;\n"
        "    }\n",
        "    if (D_80152E98 == 1) {\n"
        "        func_8038FD74_7A1424();\n"
        "        D_80152E98 = 0;\n"
        "#if %s\n"
        "        {\n"
        "            static int sssvDiagOverlay2InitLogged = 0;\n"
        "            if (!sssvDiagOverlay2InitLogged) {\n"
        "                sssvDiagOverlay2InitLogged = 1;\n"
        "                osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 init_return\\n\");\n"
        "            }\n"
        "        }\n"
        "#endif\n"
        "    }\n" % guard,
        1,
        "overlay2 init diagnostic",
    )
    rel_old = (
        "        if (gOverlayMenuState.unk27 != 0) {\n"
        "            load_data_section(D_803F2D50.segment);\n"
        "            load_level_texture_data(D_803F2D50.segment, D_803F2D50.textureBank);\n"
        "            load_water_texture();\n"
        "            gOverlayMenuState.unk27 = 0;\n"
        "            gOverlayMenuState.unk2D = 0;\n"
        "            if (D_803F6704 != 0) { // if widescreen?\n"
        "                set_tv_mode_widescreen();\n"
        "            }\n"
        "        }\n"
    )
    rel_new = (
        "        if (gOverlayMenuState.unk27 != 0) {\n"
        "#if %s\n"
        "            sssvDiagOverlay2Reloaded = 1;\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_begin frame=%%u segment=%%d texture_bank=%%d\\n\",\n"
        "                         sssvDiagOverlay2Frame, (int)D_803F2D50.segment,\n"
        "                         (int)D_803F2D50.textureBank);\n"
        "            sssv_native_gfx_diag_overlay2_arm();\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_load_data_section_enter frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "            load_data_section(D_803F2D50.segment);\n"
        "#if %s\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_load_data_section_return frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_load_level_texture_data_enter frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "            load_level_texture_data(D_803F2D50.segment, D_803F2D50.textureBank);\n"
        "#if %s\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_load_level_texture_data_return frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_load_water_texture_enter frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "            load_water_texture();\n"
        "#if %s\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_load_water_texture_return frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "            gOverlayMenuState.unk27 = 0;\n"
        "            gOverlayMenuState.unk2D = 0;\n"
        "#if %s\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_state_clear frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "            if (D_803F6704 != 0) { // if widescreen?\n"
        "#if %s\n"
        "                osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_tv_widescreen_enter frame=%%u\\n\",\n"
        "                             sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "                set_tv_mode_widescreen();\n"
        "#if %s\n"
        "                osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_tv_widescreen_return frame=%%u\\n\",\n"
        "                             sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "            }\n"
        "#if %s\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 reload_complete frame=%%u\\n\",\n"
        "                         sssvDiagOverlay2Frame);\n"
        "#endif\n"
        "        }\n"
    ) % ((guard,) * 8)
    text = _replace_count(text, rel_old, rel_new, 1,
                          "overlay2 reload branch diagnostic")
    ensure(text.count("gOverlayState = 3;") == 3,
           "overlay2 gOverlayState=3 site count drifted")
    text = text.replace(
        "gOverlayState = 3;",
        "gOverlayState = 3;\n"
        "#if %s\n"
        "    sssv_native_diag_guest_state(1u, 1u, sssvDiagOverlay2Frame,\n"
        "        (int)gGameState.level, (int)gOverlayState, (int)D_80152E90,\n"
        "        (int)D_80152E98, (int)D_803C0426, (int)D_803C042A,\n"
        "        (int)gInitialisationState, (int)gInputMode,\n"
        "        (int)gAttractModeState, (int)gLevelProgress);\n"
        "#endif" % guard)
    text = _replace_count(
        text,
        "    if ((gCameraUiState == 3) || (gCameraUiState == 4)){\n"
        "        render_terminal_background_frame();\n"
        "        return;\n"
        "    }\n",
        "    if ((gCameraUiState == 3) || (gCameraUiState == 4)){\n"
        "        render_terminal_background_frame();\n"
        "#if %s\n"
        "        sssv_native_diag_guest_state(1u, 2u, sssvDiagOverlay2Frame,\n"
        "            (int)gGameState.level, (int)gOverlayState, (int)D_80152E90,\n"
        "            (int)D_80152E98, (int)D_803C0426, (int)D_803C042A,\n"
        "            (int)gInitialisationState, (int)gInputMode,\n"
        "            (int)gAttractModeState, (int)gLevelProgress);\n"
        "        sssv_native_diag_guest_checkpoint(\n"
        "            SSSV_DIAG_STAGE_GUEST_GAMEPLAY, 0u,\n"
        "            (unsigned long long)sssvDiagOverlay2Frame,\n"
        "            (long long)gGameplayTick, (long long)gNumAnimalsInLevel,\n"
        "            (long long)gLevelProgress, (long long)gOverlayState,\n"
        "            (long long)gCurrentAnimalId,\n"
        "            (long long)((gCurrentAnimalIndex >= 0 && gCurrentAnimalIndex < 50 && gAnimalState.animals[gCurrentAnimalIndex].animal != NULL) ? gAnimalState.animals[gCurrentAnimalIndex].animal->unk4A : -1),\n"
        "            (long long)D_801E9EB8.used, 0);\n"
        "        if (sssvDiagOverlay2Reloaded != 0 || sssvDiagOverlay2Frame <= 4u) {\n"
        "            osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 frame_exit frame=%%u reload=%%d reason=terminal\\n\",\n"
        "                         sssvDiagOverlay2Frame, sssvDiagOverlay2Reloaded);\n"
        "        }\n"
        "#endif\n"
        "        return;\n"
        "    }\n" % guard,
        1,
        "overlay2 terminal-return diagnostic",
    )
    text = _replace_count(
        text,
        "    gMusicChannels3PlusNoteOn = 0;\n"
        "    gMusicChannel1NoteOn = 0;\n"
        "}\n",
        "    gMusicChannels3PlusNoteOn = 0;\n"
        "    gMusicChannel1NoteOn = 0;\n"
        "#if %s\n"
        "    sssv_native_diag_guest_state(1u, 2u, sssvDiagOverlay2Frame,\n"
        "        (int)gGameState.level, (int)gOverlayState, (int)D_80152E90,\n"
        "        (int)D_80152E98, (int)D_803C0426, (int)D_803C042A,\n"
        "        (int)gInitialisationState, (int)gInputMode,\n"
        "        (int)gAttractModeState, (int)gLevelProgress);\n"
        "    sssv_native_diag_guest_checkpoint(\n"
        "        SSSV_DIAG_STAGE_GUEST_GAMEPLAY, 0u,\n"
        "        (unsigned long long)sssvDiagOverlay2Frame,\n"
        "        (long long)gGameplayTick, (long long)gNumAnimalsInLevel,\n"
        "        (long long)gLevelProgress, (long long)gOverlayState,\n"
        "        (long long)gCurrentAnimalId,\n"
        "        (long long)((gCurrentAnimalIndex >= 0 && gCurrentAnimalIndex < 50 && gAnimalState.animals[gCurrentAnimalIndex].animal != NULL) ? gAnimalState.animals[gCurrentAnimalIndex].animal->unk4A : -1),\n"
        "        (long long)D_801E9EB8.used, 0);\n"
        "    if (sssvDiagOverlay2Reloaded != 0 || sssvDiagOverlay2Frame <= 4u) {\n"
        "        osSyncPrintf(\"SSSV_NATIVE_OVERLAY2 frame_exit frame=%%u reload=%%d reason=end\\n\",\n"
        "                     sssvDiagOverlay2Frame, sssvDiagOverlay2Reloaded);\n"
        "    }\n"
        "#endif\n"
        "}\n" % guard,
        1,
        "overlay2 frame-exit diagnostic",
    )
    text = _guest_diag_include(text, "overlay2_6A6500.c")

    def frame_marker(tag):
        return (
            "#if %s\n"
            "        sssv_native_diag_guest_checkpoint(\n"
            "            SSSV_DIAG_STAGE_GUEST_FRAME, 0u,\n"
            "            (unsigned long long)sssvDiagOverlay2Frame, %d,\n"
            "            (long long)gNumAnimalsInLevel, (long long)gLevelProgress,\n"
            "            (long long)gOverlayState, (long long)D_803C0426,\n"
            "            (long long)gAttractModeState, (long long)gInputMode,\n"
            "            (long long)D_801E9EB8.used);\n"
            "#endif\n" % (guard, tag)
        )

    # Markers are inserted around every significant frame section/call. If
    # one callee blocks, the last marker identifies the exact call and the
    # captured game state at entry. Tags are stable ordinals for analysis.
    frame_points = (
        (1, "    if (D_80152E98 == 1) {\n", "before"),
        (2, "    if ((gCameraUiState == 3) || (gCameraUiState == 4)){\n", "before"),
        (3, "    if (gLevelProgress & LEVEL_PROGRESS_FLAG_64) {\n", "before"),
        (4, "    if (gOverlayMenuState.unk0 != 0) {\n", "before"),
        (5, "        gScreenHeight = 240;\n", "after"),
        (6, "        update_fog_transition();\n", "before"),
        (7, "        gSPDisplayList(gOpaqueDL++, D_01003498_3CD68);\n", "before"),
        (8, "        func_8032F950_741000();\n", "before"),
        (9, "        if (gWaterAnimState.unk20F == 0) {\n", "before"),
        (10, "        func_802B4D20_6C63D0();\n", "before"),
        (11, "        func_802B4D20_6C63D0();\n", "after"),
        (12, "        func_802DA7F0_6EBEA0();\n", "before"),
        (13, "        func_802DA7F0_6EBEA0();\n", "after"),
        (14, "        func_802D6738_6E7DE8();\n", "before"),
        (15, "        func_802D6738_6E7DE8();\n", "after"),
        (16, "        func_802CB394_6DCA44(gDisplayListContext);\n", "before"),
        (17, "        func_802CB394_6DCA44(gDisplayListContext);\n", "after"),
        (18, "        func_802DE950_6F0000();\n", "before"),
        (19, "        func_802DE950_6F0000();\n", "after"),
        (20, "        func_802C8878_6D9F28();\n", "before"),
        (21, "        func_802C8878_6D9F28();\n", "after"),
        (22, "        func_802E072C_6F1DDC(0);\n", "before"),
        (23, "        func_802E072C_6F1DDC(0);\n", "after"),
        (24, "        func_8029F7D4_6B0E84(gDisplayListContext, &D_801E9EB8);\n", "before"),
        (25, "        func_8029F7D4_6B0E84(gDisplayListContext, &D_801E9EB8);\n", "after"),
        (26, "            draw_visible_world_cell_opaque_pass(gDisplayListContext);\n", "before"),
        (27, "            draw_visible_world_cell_opaque_pass(gDisplayListContext);\n", "after"),
        (28, "        func_80297628_6A8CD8(D_803C0740, gDisplayListContext);\n", "before"),
        (29, "        func_80297628_6A8CD8(D_803C0740, gDisplayListContext);\n", "after"),
        (30, "            func_802D5AD8_6E7188(0, 1);\n", "before"),
        (31, "            func_802D5AD8_6E7188(0, 1);\n", "after"),
        (32, "        draw_visible_world_cell_translucent_pass(gDisplayListContext);\n", "before"),
        (33, "        draw_visible_world_cell_translucent_pass(gDisplayListContext);\n", "after"),
        (34, "            func_802D5AD8_6E7188(1, 8);\n", "before"),
        (35, "            func_802D5AD8_6E7188(1, 8);\n", "after"),
        (36, "        func_8029BB94_6AD244();\n", "before"),
        (37, "        func_8029BB94_6AD244();\n", "after"),
        (38, "        func_803572F0_7689A0(); // check health?\n", "before"),
        (39, "        func_803572F0_7689A0(); // check health?\n", "after"),
        (40, "        func_80357480_768B30(); // check if level failed\n", "before"),
        (41, "        func_80357480_768B30(); // check if level failed\n", "after"),
        (42, "        func_80357438_768AE8(); // load game(?) after delay?\n", "before"),
        (43, "        func_80357438_768AE8(); // load game(?) after delay?\n", "after"),
        (44, "        display_trails();\n", "before"),
        (45, "        display_trails();\n", "after"),
        (46, "        func_802FF25C_71090C();\n", "before"),
        (47, "        func_802FF25C_71090C();\n", "after"),
        (48, "        func_80299140_6AA7F0();\n", "before"),
        (49, "        func_80299140_6AA7F0();\n", "after"),
        (50, "        if (gOverlayMenuState.unk27 != 0) {\n", "before"),
        (51, "        if (gSpeakerUpdatesThisFrame == 0) {\n", "before"),
        (52, "        if (D_803C0426 != 0) {\n", "before"),
        (53, "        if (gInputMode == INPUT_MODE_DISABLED) {\n", "before"),
        (54, "        update_rumble(0);\n", "before"),
        (55, "    check_cheats(gControllerInput);\n", "before"),
        (56, "    perform_screen_transition();\n", "after"),
        (57, "        render_terminal_background_frame();\n", "before"),
        (58, "        func_8038F414_7A0AC4();\n", "before"),
        (59, "        func_8038FF68_7A1618();\n", "before"),
        (60, "            func_80398630_7A9CE0();\n", "before"),
        (61, "        func_8038FD74_7A1424();\n", "before"),
        (62, "        func_80397840_7A8EF0();\n", "before"),
        (63, "        func_80397840_7A8EF0();\n", "after"),
        (64, "        func_802FA6D8_70BD88();\n", "before"),
        (65, "        func_802FA6D8_70BD88();\n", "after"),
    )
    for tag, anchor, where in frame_points:
        marker = frame_marker(tag)
        if where == "before":
            text = insert_before_once(text, anchor, marker,
                                      "overlay2 frame point %d" % tag)
        else:
            text = insert_after_once(text, anchor, marker,
                                     "overlay2 frame point %d" % tag)
    return text


TRANSFORM_THREAD6_BEGIN_FRAME_ANCHOR = "        gFrameContextPtr = temp_a0;\n"


def transform_thread6_production_scene(text):
    """Mark each thread-7 frame context unknown before overlay dispatch.

    Production staging: the observer call only writes host-owned snapshot
    state keyed by the frame's framebuffer pointer. Overlay1/overlay2 then
    publish the scene state that generated the frame's display list. Exact
    anchors fail closed on pinned drift.
    """
    text = _replace_count(
        text,
        "#include <ultra64.h>\n",
        "#include <ultra64.h>\n"
        "extern void sssv_native_scene_begin_frame(const void *framebuffer);\n",
        1,
        "thread6 scene declaration",
    )
    old = (TRANSFORM_THREAD6_BEGIN_FRAME_ANCHOR +
           "        if (D_80152E9C == 0) {\n")
    new = (TRANSFORM_THREAD6_BEGIN_FRAME_ANCHOR +
           "        sssv_native_scene_begin_frame((const void *)gFrameContextPtr->framebuffer);\n"
           "        if (D_80152E9C == 0) {\n")
    text = _replace_count(text, old, new, 1, "thread7 scene begin")
    return text


def transform_scene_observe_overlay1(text):
    """Read-only production scene snapshot inside render_title_screen_frame.

    Captures the pre-switch gIntroSceneState, the PRESS START window and the
    exact PRESS START draw branch, the tail logo-spin block flag, and metadata
    into a host-owned snapshot keyed by the frame's framebuffer. It writes only
    function-local sssvObs* variables; no original game state is assigned.
    """
    text = _replace_count(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_scene_observe.h"\n',
        1,
        "overlay1 scene header",
    )
    text = _replace_count(
        text,
        "void render_title_screen_frame(FrameContext *arg0) {\n",
        "void render_title_screen_frame(FrameContext *arg0) {\n"
        "    unsigned int sssvObsSceneState = 0;\n"
        "    unsigned int sssvObsTitleCounter = 0;\n"
        "    unsigned int sssvObsPressWindow = 0;\n"
        "    unsigned int sssvObsPressDrawn = 0;\n"
        "    unsigned int sssvObsSpin = 0;\n"
        "    unsigned int sssvObsNewscaster = 0;\n"
        "    unsigned int sssvObsTimer = 0;\n"
        "    unsigned int sssvObsStartReady = 0;\n"
        "    unsigned int sssvObsPad = 0;\n"
        "    unsigned int sssvObsGuard00c = 0;\n"
        "    unsigned int sssvObsGuard020 = 0;\n"
        "    unsigned int sssvObsTransitionPending = 0;\n",
        1,
        "overlay1 scene locals",
    )
    old_capture = (
        "    gControllerInput = &gControllerPads[D_801D9ED0];\n"
        "\n"
        "    switch (gIntroSceneState) {\n"
    )
    new_capture = (
        "    gControllerInput = &gControllerPads[D_801D9ED0];\n"
        "\n"
        "    sssvObsSceneState = (unsigned int)gIntroSceneState;\n"
        "    sssvObsTitleCounter = (unsigned int)D_80299E1C_63D4BC;\n"
        "    sssvObsPressWindow = (unsigned int)((gIntroSceneState == 3) &&\n"
        "        (D_80299E1C_63D4BC < 1800));\n"
        "    sssvObsNewscaster = (unsigned int)D_80299FF0_63D690;\n"
        "    sssvObsTimer = (unsigned int)D_80299E08_63D4A8;\n"
        "\n"
        "    switch (gIntroSceneState) {\n"
    )
    text = _replace_count(text, old_capture, new_capture, 1,
                          "overlay1 scene capture")
    text = _replace_count(
        text,
        "        if ((D_80299E1C_63D4BC < 1800) && (gControllerConnected != 0)) {\n"
        "            // PRESS START\n"
        "            display_text_centered(&gMainDL, get_message_address_by_id(MSG_PRESS_START), 0xA0, 0xC8, 16.0f, 16.0f);\n"
        "        }\n",
        "        if ((D_80299E1C_63D4BC < 1800) && (gControllerConnected != 0)) {\n"
        "            // PRESS START\n"
        "            display_text_centered(&gMainDL, get_message_address_by_id(MSG_PRESS_START), 0xA0, 0xC8, 16.0f, 16.0f);\n"
        "            sssvObsPressDrawn = 1u;\n"
        "        }\n",
        1,
        "overlay1 press start branch",
    )
    text = _replace_count(
        text,
        "    if (D_8029A020_63D6C0 != 0) {\n"
        "        D_8029A030_63D6D0 = 0xFF;\n",
        "    if (D_8029A020_63D6C0 != 0) {\n"
        "        sssvObsSpin = 1u;\n"
        "        D_8029A030_63D6D0 = 0xFF;\n",
        1,
        "overlay1 logo spin block",
    )
    old_start_guard = (
        "    if ((gControllerInput->button & START_BUTTON) &&\n"
        "        (gIntroSceneState == 3) &&\n"
        "        (D_8029A00C_63D6AC == 0) &&\n"
        "        (D_8029A020_63D6C0 == 0)) {\n"
    )
    new_start_guard = (
        "    sssvObsGuard00c = (unsigned int)D_8029A00C_63D6AC;\n"
        "    sssvObsGuard020 = (unsigned int)D_8029A020_63D6C0;\n"
        "    sssvObsPad = (unsigned int)(gControllerInput != NULL ? gControllerInput->button : 0);\n"
        "    sssvObsStartReady = (unsigned int)((gIntroSceneState == 3) &&\n"
        "        (D_8029A00C_63D6AC == 0) &&\n"
        "        (D_8029A020_63D6C0 == 0));\n"
        + old_start_guard
    )
    text = _replace_count(text, old_start_guard, new_start_guard, 1,
                          "overlay1 START readiness capture")
    old_tail = (
        "    }\n"
        "}\n"
        "#undef D_8029A024_63D6C4\n"
    )
    new_tail = (
        "    }\n"
        "    sssvObsTransitionPending = (unsigned int)gIntroTransitionPending;\n"
        "    sssv_native_scene_observe_overlay1(\n"
        "        (const void *)arg0->framebuffer,\n"
        "        sssvObsSceneState,\n"
        "        (unsigned int)gOverlayState,\n"
        "        (unsigned int)(gControllerConnected != 0),\n"
        "        sssvObsTitleCounter,\n"
        "        sssvObsPressWindow,\n"
        "        sssvObsPressDrawn,\n"
        "        sssvObsSpin,\n"
        "        sssvObsNewscaster,\n"
        "        sssvObsTimer,\n"
        "        sssvObsStartReady,\n"
        "        sssvObsPad,\n"
        "        sssvObsGuard00c,\n"
        "        sssvObsGuard020,\n"
        "        sssvObsTransitionPending);\n"
        "}\n"
        "#undef D_8029A024_63D6C4\n"
    )
    text = _replace_count(text, old_tail, new_tail, 1,
                          "overlay1 scene observe call")
    return text


def transform_mods_intro_input(text):
    """Route title/startup button policy through the shared native snapshot.

    The only controller-button reads in overlay1_6384F0.c are the four guard
    expressions below. They are replaced with one local effective-button value
    computed by sssv_native_mods_intro_input(), which preserves the original
    behavior at defaults and adds opt-in title A/B and fresh-save skip modes.
    The existing transition guards, fades, audio shutdown, readiness flags,
    attract-mode handling and observer markers stay untouched. Exact anchors
    fail closed on drift and the transform is idempotent-rejected.
    """
    ensure("sssv_native_mods_intro_input(" not in text and
           "sssvIntroButtons" not in text,
           "overlay1 mods input policy is already transformed")
    text = _replace_count(
        text,
        '#include "sssvnx_scene_observe.h"\n',
        '#include "sssvnx_scene_observe.h"\n'
        '#include "sssvnx_mods.h"\n',
        1,
        "overlay1 mods header",
    )
    anchor = "    gControllerInput = &gControllerPads[D_801D9ED0];\n"
    injection = (
        "    unsigned int sssvIntroButtons = 0u;\n"
        "    unsigned int sssvIntroSkipBypass = 0u;\n"
        "    sssv_native_mods_intro_input(\n"
        "        (unsigned int)gControllerInput->button,\n"
        "        (unsigned int)gIntroSceneState,\n"
        "        (unsigned int)D_80299E04_63D4A4,\n"
        "        (unsigned int)D_80299E08_63D4A8,\n"
        "        (unsigned int)D_8029A020_63D6C0,\n"
        "        (unsigned int)D_8029A00C_63D6AC,\n"
        "        (unsigned int)D_80299E1C_63D4BC,\n"
        "        (unsigned int)(gEepromGlobal.unk8 & 1),\n"
        "        &sssvIntroButtons,\n"
        "        &sssvIntroSkipBypass);\n"
    )
    text = _replace_count(text, anchor, anchor + injection, 1,
                          "overlay1 mods input policy call")
    text = _replace_count(
        text,
        "    if ((gControllerInput->button & START_BUTTON) &&\n"
        "        (gIntroSceneState == 3) &&\n",
        "    if ((sssvIntroButtons & START_BUTTON) &&\n"
        "        (gIntroSceneState == 3) &&\n",
        1,
        "overlay1 title start guard buttons",
    )
    text = _replace_count(
        text,
        "        if (((gControllerInput->button & START_BUTTON) == 0) &&\n"
        "            ((gControllerInput->button & A_BUTTON) == 0)) {\n",
        "        if (((sssvIntroButtons & START_BUTTON) == 0) &&\n"
        "            ((sssvIntroButtons & A_BUTTON) == 0)) {\n",
        1,
        "overlay1 hold-guard buttons",
    )
    text = _replace_count(
        text,
        "    if (gControllerInput->button & START_BUTTON) {\n",
        "    if (sssvIntroButtons & START_BUTTON) {\n",
        1,
        "overlay1 startup start guard buttons",
    )
    text = _replace_count(
        text,
        "                    if (((gIntroSceneState == 0) || (gIntroSceneState == 1) || (gIntroSceneState == 2) || (gIntroSceneState == 9)) && ((gEepromGlobal.unk8 & 1) == 1)) {\n",
        "                    if (((gIntroSceneState == 0) || (gIntroSceneState == 1) || (gIntroSceneState == 2) || (gIntroSceneState == 9)) && ((gEepromGlobal.unk8 & 1) == 1) && (sssvIntroSkipBypass == 0u)) {\n",
        1,
        "overlay1 fresh-save startup skip guard",
    )
    ensure(text.count("gControllerInput->button &") == 0 and
           text.count("gControllerInput->button") == 2,
           "overlay1 still reads raw buttons in title guards")
    return text


def transform_visibility_detail_distance(text):
    """Extend the animal model-to-sprite transition through the shared snapshot.

    The two gLodDetailState thresholds in visibility.c are squared-distance
    tests. With Extended selected (and while the modelview matrix pool has
    headroom) the threshold is multiplied by four (2x distance); the visibility
    cutoffs, collision, simulation and world streaming stay untouched. Exact
    anchors fail closed on source drift.
    """
    ensure("sssv_native_mods_lod_threshold(" not in text,
           "visibility detail distance is already transformed")
    text = replace_once(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_mods.h"\n',
        "visibility mods header",
    )
    text = _replace_count(
        text,
        "            if (fov < 0x31000) {\n",
        "            if (fov < sssv_native_mods_lod_threshold(0x31000u, "
        "(uint32_t)gDisplayListContext->usedModelViewMtxs)) {\n",
        1,
        "visibility fov lod threshold",
    )
    text = _replace_count(
        text,
        "                if ((fov < 49 * 4096)) {\n",
        "                if ((fov < sssv_native_mods_lod_threshold(49u * 4096u, "
        "(uint32_t)gDisplayListContext->usedModelViewMtxs))) {\n",
        1,
        "visibility simple lod threshold",
    )
    return text


def transform_widescreen_visibility(text):
    """Expand horizontal CPU visibility into the SDK-visible aspect margins.

    The SDK maps a 320/304-wide N64 canvas through AdjXForAspectRatio while
    RDP scissors scale across the full output. A snapshot of the real SDK
    viewport/scissor/aspect publishes the horizontal U10.2 bounds that are
    actually visible. Only horizontal acceptance changes; vertical cutoffs,
    distance tests, world-cell checks, LOD state and return codes stay intact,
    so reflection paths and gameplay decisions are preserved.
    """
    ensure("sssv_native_widescreen_visible_x(" not in text,
           "visibility widescreen transform is already applied")
    text = replace_once(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_widescreen.h"\n',
        "visibility widescreen header",
    )
    local_decl = (
        "    float sssvVisMinX;\n"
        "    float sssvVisMaxX;\n"
        "    sssv_native_widescreen_visible_x((int)gScreenWidth, "
        "&sssvVisMinX, &sssvVisMaxX);\n"
    )
    signatures = (
        "s16 classify_visibility_and_draw_fov_mask(s32 arg0, s32 arg1, s32 arg2, s32 arg3, u8 fovImageIdx, s16 red, s16 green, s16 blue, s8 arg8, u8 arg9) {\n",
        "s16 classify_visibility_simple(s32 arg0, s32 arg1, s32 arg2, s32 arg3, s8 arg4) {\n",
        "s16 classify_particle_visibility(s32 arg0, s32 arg1, s32 arg2, s8 arg3) {\n",
    )
    for signature in signatures:
        text = _replace_count(text, signature, signature + local_decl, 1,
                              "visibility widescreen locals")
    # fov-mask visibility gate. In the pinned source xl/yh are the horizontal
    # left/right edges and yl/xh are the vertical top/bottom edges despite the
    # historical local names: xl = sp12C - sp2C, yh = sp12C + sp2C,
    # yl = sp128 - sp2C, xh = sp128 + sp2C (the gSPScisTextureRectangle call
    # also passes yh as xh and xh as yh). Keep the vertical xh guard intact
    # and expand the horizontal left/right acceptance only.
    text = _replace_count(
        text,
        "        if (xl < gScreenWidth * 4 && xh > 0.0f && yh > 0.0f) {\n",
        "        if (xl < sssvVisMaxX && xh > 0.0f && yh > sssvVisMinX) {\n",
        1,
        "visibility fov-mask horizontal bounds",
    )
    text = _replace_count(
        text,
        "        if ((gScreenWidth * 4 < xl) && (gScreenWidth * 4 < temp_f14 - sp2C)) {\n",
        "        if ((sssvVisMaxX < xl) && (sssvVisMaxX < temp_f14 - sp2C)) {\n",
        1,
        "visibility ground horizontal bound",
    )
    # Keep the original vertical guard at `yl`/`temp_f162` untouched: it is a
    # vertical cutoff even though the pinned source compares it against the
    # original width-derived threshold. The fail-closed check below requires
    # that single remaining gScreenWidth * 4 expression.
    vertical_guard = (
        "        if ((gScreenWidth * 4 < yl) && "
        "(gScreenWidth * 4 < temp_f162 - sp2C)) {\n")
    text = _replace_count(
        text,
        "        if (((gScreenWidth * 4) > (width - temp_f0)) &&\n"
        "            ((height + temp_f0) > 0.0f) &&\n"
        "            ((width + temp_f0) > 0.0f)) {\n",
        "        if (((sssvVisMaxX) > (width - temp_f0)) &&\n"
        "            ((height + temp_f0) > 0.0f) &&\n"
        "            ((width + temp_f0) > sssvVisMinX)) {\n",
        1,
        "visibility simple horizontal bounds",
    )
    text = _replace_count(
        text,
        "        if ((sp88 < 0) || ((gScreenWidth * 4) < sp88)) {\n",
        "        if ((sp88 < sssvVisMinX) || (sssvVisMaxX < sp88)) {\n",
        1,
        "visibility particle horizontal bounds",
    )
    ensure(text.count("sssv_native_widescreen_visible_x(") == 3,
           "visibility widescreen helper call count drifted")
    # 5 horizontal max uses + 6 declaration/helper-argument tokens, and
    # 3 horizontal min uses + 6 declaration/helper-argument tokens.
    ensure(text.count("sssvVisMaxX") == 11 and text.count("sssvVisMinX") == 9,
           "visibility widescreen bounds drifted")
    ensure(vertical_guard in text and text.count("gScreenWidth * 4") == 2,
           "visibility vertical cutoff changed")
    return text


def transform_widescreen_billboards(text):
    """Use 2D-visible horizontal bounds and wide texrects for world sprites.

    Billboard/particle world sprites are emitted as 2D textured rectangles.
    Their bounds must follow the 2D aspect-compressed scissor mapping, and
    rectangles touching the expanded margins can have negative/out-of-range
    coordinates that the stock gSPScisTextureRectangle clamp would cut or
    wrap. Route each world emitter through the shared 3-packet wide-texture-
    rectangle helper (regular TEXRECT when coordinates are in range). HUD,
    menus and fonts are untouched.
    """
    ensure("sssvnx_world_texrect(" not in text,
           "billboards widescreen transform is already applied")
    text = replace_once(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_widescreen.h"\n'
        '#include "sssvnx_world_texrect.h"\n',
        "billboards widescreen headers",
    )
    local_decl = (
        "    float sssvWidescreenMinX;\n"
        "    float sssvWidescreenMaxX;\n"
        "    sssv_native_widescreen_visible_2d_x((int)gScreenWidth, "
        "&sssvWidescreenMinX, &sssvWidescreenMaxX);\n"
    )
    signatures = (
        "void draw_energy_billboard_texrect(Gfx **dl, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s16 arg5, s32 arg6) {\n",
        "void draw_collectible_billboard_texrect(Gfx **dl, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s16 arg5, s32 arg6) {\n",
        "void draw_dualscale_billboard_texrect(Gfx **dl, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s16 arg5, s32 arg6, s32 arg7) {\n",
        "void draw_particle_billboard_texrect(Gfx **dl, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s16 arg5, s32 arg6, s32 arg7, u8 arg8, s16 arg9) {\n",
    )
    for signature in signatures:
        text = _replace_count(text, signature, signature + local_decl, 1,
                              "billboards widescreen locals")
    old_bounds = ("if ((xl < (gScreenWidth * 4)) && (yl < 960.0f) && "
                  "(xh > 0.0f) && (yh > 0.0f)) {")
    new_bounds = ("if ((xl < sssvWidescreenMaxX) && (yl < 960.0f) && "
                  "(xh > sssvWidescreenMinX) && (yh > 0.0f)) {")
    text = _replace_count(text, old_bounds, new_bounds, 4,
                          "billboards 2D horizontal bounds")
    matches = list(re.finditer(
        r"gSPScisTextureRectangle\(\n(\s*)/\* pkt  \*/ \(\*dl\)\+\+,",
        text))
    ensure(len(matches) == 4,
           "billboards expected 4 world texrect emitters, found %d" %
           len(matches))
    text = re.sub(
        r"gSPScisTextureRectangle\(\n(\s*)/\* pkt  \*/ \(\*dl\)\+\+,",
        r"sssvnx_world_texrect(\n\1/* pkt  */ &(*dl),",
        text)
    ensure("gSPScisTextureRectangle(" not in text,
           "billboards unhandled texrect emitter remains")
    return text


def transform_widescreen_starfield(text):
    """Apply the 2D-visible bounds and wide texrect path to starfield stars."""
    ensure("sssvnx_world_texrect(" not in text,
           "starfield widescreen transform is already applied")
    text = replace_once(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_widescreen.h"\n'
        '#include "sssvnx_world_texrect.h"\n',
        "starfield widescreen headers",
    )
    signature = (
        "void draw_star_billboard_texrect(Gfx **dl, s32 arg1, s32 arg2, s32 arg3, s16 arg4, s16 arg5, s32 arg6) {\n"
    )
    local_decl = (
        "    float sssvWidescreenMinX;\n"
        "    float sssvWidescreenMaxX;\n"
        "    sssv_native_widescreen_visible_2d_x((int)gScreenWidth, "
        "&sssvWidescreenMinX, &sssvWidescreenMaxX);\n"
    )
    text = _replace_count(text, signature, signature + local_decl, 1,
                          "starfield widescreen locals")
    text = _replace_count(
        text,
        "                    if ((xl < (gScreenWidth * 4)) && (yl < 960.0f) && (xh > 0.0f) && (yh > 0.0f)) {\n",
        "                    if ((xl < sssvWidescreenMaxX) && (yl < 960.0f) && "
        "(xh > sssvWidescreenMinX) && (yh > 0.0f)) {\n",
        1,
        "starfield 2D horizontal bounds",
    )
    # The optional scene-observe transform wraps the same condition in its
    # diagnostic gate; keep that predicate consistent with the real gate.
    text = text.replace(
        "((xl < (gScreenWidth * 4)) && (yl < 960.0f) && (xh > 0.0f) && (yh > 0.0f))",
        "((xl < sssvWidescreenMaxX) && (yl < 960.0f) && "
        "(xh > sssvWidescreenMinX) && (yh > 0.0f))")
    matches = list(re.finditer(
        r"gSPScisTextureRectangle\(\n(\s*)/\* pkt  \*/ \(\*dl\)\+\+,",
        text))
    ensure(len(matches) == 1,
           "starfield expected 1 texrect emitter, found %d" % len(matches))
    text = re.sub(
        r"gSPScisTextureRectangle\(\n(\s*)/\* pkt  \*/ \(\*dl\)\+\+,",
        r"sssvnx_world_texrect(\n\1/* pkt  */ &(*dl),",
        text)
    ensure("gSPScisTextureRectangle(" not in text,
           "starfield unhandled texrect emitter remains")
    return text


def transform_widescreen_overlay2(text):
    """Select bounded original framing for non-interactive overlay-2 levels.

    Interactive levels 1..32 keep the SDK widescreen visibility. Bounded
    cinematic levels use the authored 320-wide canvas and Fast3D scissor
    compression so 3D, 2D and scissor share one centered original-framing
    mapping. This is a generic presentation classification, not a level- or
    mask-specific color fill.
    """
    ensure("sssv_widescreen_bounded_original_level" not in text,
           "overlay2 widescreen transform is already applied")
    text = replace_once(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_widescreen.h"\n',
        "overlay2 widescreen header",
    )
    text = _replace_count(
        text,
        "        gScreenWidth = D_803F2D50.screenWidth;\n",
        "        gScreenWidth = sssv_widescreen_bounded_original_level("
        "(int)gGameState.level) ? 320 : D_803F2D50.screenWidth;\n",
        1,
        "overlay2 bounded original framing width",
    )
    return text


def transform_scene_observe_overlay2(text):
    """Read-only production scene snapshot at overlay2 frame entry.

    Includes source-backed menu/bank, level-load, guarded player and input
    fields, plus read-only fade, camera visibility/cell, translucent world-cell
    queue, particle ID masks and ID35 color summaries.
    Every inserted assignment targets a function-local sssvObs* variable; no
    original game state is written.
    """
    ensure("sssvnx_scene_observe.h" not in text and
           "sssvObsParticleIds0" not in text,
           "overlay2 scene observe is already transformed")
    # Diagnostic classification only: particle 0x23 is table row 35
    # (D_803A20C0_7B3770[35]); primaryColor is RGBA5551, so 5-bit R/G/B >= 24
    # with the other two <= 8 identifies a saturated primary RGB emitter.
    # Everything else (including the warm neutral dizzy-star palette) counts
    # as other. The particle ID masks cover IDs 0..127 in four 32-bit words.
    text = _replace_count(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_scene_observe.h"\n'
        'extern struct084 D_803D6120;\n'
        'extern u8 D_803F2C6D;\n'
        'extern struct074 D_803A7114_7B87C4[128];\n',
        1,
        "overlay2 scene header",
    )
    old = "void func_80294E50_6A6500(void) {\n    s16 width;\n"
    new = (
        "void func_80294E50_6A6500(void) {\n"
        "    s16 width;\n"
        "    unsigned int sssvObsMenuFlow = (unsigned int)gOverlayMenuState.unk29;\n"
        "    int sssvObsMenuScreen = (int)gOverlayMenuState.unk18;\n"
        "    int sssvObsMenuAnim = (int)gOverlayMenuState.unk1A;\n"
        "    unsigned int sssvObsMenuSub = (unsigned int)D_803F7DA8.unk2F;\n"
        "    unsigned int sssvObsMenuChoice = (unsigned int)D_803F7DA8.unk30;\n"
        "    unsigned int sssvObsBank = (unsigned int)D_803F7DA8.bank;\n"
        "    int sssvObsCurLevel = (int)D_803F7DA8.currentLevel;\n"
        "    unsigned int sssvObsLevelReady = (unsigned int)D_803F2D50.ready;\n"
        "    int sssvObsLoadedLevel = (int)D_80204280;\n"
        "    unsigned int sssvObsAnimals = (unsigned int)gNumAnimalsInLevel;\n"
        "    unsigned int sssvObsPlayerOk = 0u;\n"
        "    int sssvObsPlayerId = (int)gCurrentAnimalId;\n"
        "    int sssvObsPlayerX = 0;\n"
        "    int sssvObsPlayerY = 0;\n"
        "    int sssvObsPlayerZ = 0;\n"
        "    int sssvObsPlayerHeading = 0;\n"
        "    int sssvObsPlayerHealth = 0;\n"
        "    unsigned int sssvObsPlayerMove = 0u;\n"
        "    unsigned int sssvObsPlayerState = 0u;\n"
        "    unsigned int sssvObsPlayerCanMove = 0u;\n"
        "    unsigned int sssvObsPad = (unsigned int)(gControllerInput != NULL ? gControllerInput->button : 0);\n"
        "    unsigned int sssvObsGameA = (unsigned int)gAnimalState.curAButton;\n"
        "    unsigned int sssvObsGameB = (unsigned int)gAnimalState.curBButton;\n"
        "    unsigned int sssvObsGameLr = (unsigned int)gAnimalState.curLRTrigger;\n"
        "    unsigned int sssvObsGameDpad = (unsigned int)((gAnimalState.curDPadUp != 0 ? 1u : 0u) | (gAnimalState.curDPadDown != 0 ? 2u : 0u) | (gAnimalState.curDPadLeft != 0 ? 4u : 0u) | (gAnimalState.curDPadRight != 0 ? 8u : 0u));\n"
        "    int sssvObsStickX = (int)gAnimalState.stickX;\n"
        "    int sssvObsStickY = (int)gAnimalState.stickY;\n"
        "    unsigned int sssvObsGameplayTick = (unsigned int)gGameplayTick;\n"
        "    unsigned int sssvObsTasks = (unsigned int)gTasksCompleted;\n"
        "    unsigned int sssvObsPowercells = (unsigned int)gGameState.powercells;\n"
        "    unsigned int sssvObsObjects = (unsigned int)D_801E9EB8.used;\n"
        "    unsigned int sssvObsParticles = 0u;\n"
        "    unsigned int sssvObsParticleIndex = 0u;\n"
        "    unsigned int sssvObsFadeState = (unsigned int)gScreenTransition.unk0;\n"
        "    int sssvObsFadeId = (int)gScreenTransition.transitionId;\n"
        "    unsigned int sssvObsFadeStep = (unsigned int)gScreenTransition.unk2;\n"
        "    unsigned int sssvObsFadeTimer = (unsigned int)gScreenTransition.unk6;\n"
        "    int sssvObsCamId = (int)gCameraId;\n"
        "    int sssvObsCamMode = 0;\n"
        "    int sssvObsCamArea = 0;\n"
        "    int sssvObsCamCell = 0;\n"
        "    int sssvObsCamX = 0;\n"
        "    int sssvObsCamY = 0;\n"
        "    int sssvObsCamZ = 0;\n"
        "    unsigned int sssvObsCamMask = 0u;\n"
        "    unsigned int sssvObsXluEnabled = 0u;\n"
        "    unsigned int sssvObsXluDl = 0u;\n"
        "    unsigned int sssvObsParticles35 = 0u;\n"
        "    unsigned int sssvObsParticlesOther = 0u;\n"
        "    unsigned int sssvObsParticleIds0 = 0u;\n"
        "    unsigned int sssvObsParticleIds1 = 0u;\n"
        "    unsigned int sssvObsParticleIds2 = 0u;\n"
        "    unsigned int sssvObsParticleIds3 = 0u;\n"
        "    unsigned int sssvObsP35Red = 0u;\n"
        "    unsigned int sssvObsP35Green = 0u;\n"
        "    unsigned int sssvObsP35Blue = 0u;\n"
        "    unsigned int sssvObsP35Other = 0u;\n"
        "    unsigned int sssvObsP35EnvBad = 0u;\n"
        "    unsigned int sssvObsColorR = 0u;\n"
        "    unsigned int sssvObsColorG = 0u;\n"
        "    unsigned int sssvObsColorB = 0u;\n"
        "    int sssvObsCellX = 0;\n"
        "    int sssvObsCellZ = 0;\n"
        "    int sssvObsWaterTileX = (int)D_803F2D50.waterTileX;\n"
        "    int sssvObsWaterTileZ = (int)D_803F2D50.waterTileZ;\n"
        "    int sssvObsWaterTileW = (int)D_803F2D50.waterTileWidth;\n"
        "    int sssvObsWaterTileD = (int)D_803F2D50.waterTileDepth;\n"
        "    int sssvObsWaterMode = (int)D_803F2D50.waterMode;\n"
        "    int sssvObsWaterFrame = (int)gWaterAnimState.textureFrame;\n"
        "    int sssvObsWaterBlend = (int)gWaterAnimState.textureBlend;\n"
        "    int sssvObsWaterPhase = (int)gWaterAnimState.unk204;\n"
        "    int sssvObsWaterScroll = (int)gWaterAnimState.unk20C;\n"
        "    int sssvObsWaterTick = (int)gWaterAnimState.unk20F;\n"
        "    unsigned int sssvObsWaterVisible = (unsigned int)((gCameraVisibilityMask[0] & 0x20) != 0);\n"
        "    int sssvObsFogMin = (int)gFogState.min;\n"
        "    int sssvObsFogMax = (int)gFogState.max;\n"
        "    int sssvObsFogR = (int)gFogState.r;\n"
        "    int sssvObsFogG = (int)gFogState.g;\n"
        "    int sssvObsFogB = (int)gFogState.b;\n"
        "    if ((gCameraId >= 0) && (gCameraId < 2)) {\n"
        "        sssvObsCamMode = (int)gCameras[gCameraId].cameraMode;\n"
        "        sssvObsCamArea = (int)gCameras[gCameraId].useAreaVisibility;\n"
        "        sssvObsCamCell = (int)gCameras[gCameraId].cellIndex;\n"
        "        sssvObsCamX = (int)gCameras[gCameraId].eyeX;\n"
        "        sssvObsCamY = (int)gCameras[gCameraId].eyeY;\n"
        "        sssvObsCamZ = (int)gCameras[gCameraId].eyeZ;\n"
        "    }\n"
        "    for (sssvObsCellZ = 0; sssvObsCellZ < 6; ++sssvObsCellZ) {\n"
        "        for (sssvObsCellX = 0; sssvObsCellX < 4; ++sssvObsCellX) {\n"
        "            if ((gCameraVisibilityMask[sssvObsCellZ] & (1u << sssvObsCellX)) != 0u) {\n"
        "                sssvObsCamMask |= 1u << (sssvObsCellZ * 4 + sssvObsCellX);\n"
        "            }\n"
        "            if (gWorldCellTranslucentEnabled[sssvObsCellX][sssvObsCellZ] == 1) {\n"
        "                sssvObsXluEnabled |= 1u << (sssvObsCellZ * 4 + sssvObsCellX);\n"
        "            }\n"
        "            if (gWorldCellTranslucentDisplayLists[sssvObsCellX][sssvObsCellZ] != NULL) {\n"
        "                sssvObsXluDl |= 1u << (sssvObsCellZ * 4 + sssvObsCellX);\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "    if ((gNumAnimalsInLevel > 0) && (gCurrentAnimalIndex >= 0) && (gCurrentAnimalIndex < 50) && (gAnimalState.animals[gCurrentAnimalIndex].animal != NULL)) {\n"
        "        Animal *sssvObsPlayer = gAnimalState.animals[gCurrentAnimalIndex].animal;\n"
        "        sssvObsPlayerOk = 1u;\n"
        "        sssvObsPlayerX = (int)sssvObsPlayer->position.xPos.h;\n"
        "        sssvObsPlayerY = (int)sssvObsPlayer->position.yPos.h;\n"
        "        sssvObsPlayerZ = (int)sssvObsPlayer->position.zPos.h;\n"
        "        sssvObsPlayerHeading = (int)sssvObsPlayer->heading;\n"
        "        sssvObsPlayerHealth = (int)sssvObsPlayer->Info.health;\n"
        "        sssvObsPlayerMove = (unsigned int)sssvObsPlayer->movementState;\n"
        "        sssvObsPlayerState = (unsigned int)sssvObsPlayer->state;\n"
        "        sssvObsPlayerCanMove = (unsigned int)(sssvObsPlayer->unk4A == 0);\n"
        "    }\n"
        "    for (sssvObsParticleIndex = 0u; sssvObsParticleIndex < 255u; ++sssvObsParticleIndex) {\n"
        "        if (D_803D6120.particles[sssvObsParticleIndex].unk18 != 0) {\n"
        "            sssvObsParticles++;\n"
        "            if (D_803D6120.particles[sssvObsParticleIndex].id < 32) {\n"
        "                sssvObsParticleIds0 |= 1u << (unsigned int)D_803D6120.particles[sssvObsParticleIndex].id;\n"
        "            } else if (D_803D6120.particles[sssvObsParticleIndex].id < 64) {\n"
        "                sssvObsParticleIds1 |= 1u << ((unsigned int)D_803D6120.particles[sssvObsParticleIndex].id - 32u);\n"
        "            } else if (D_803D6120.particles[sssvObsParticleIndex].id < 96) {\n"
        "                sssvObsParticleIds2 |= 1u << ((unsigned int)D_803D6120.particles[sssvObsParticleIndex].id - 64u);\n"
        "            } else if (D_803D6120.particles[sssvObsParticleIndex].id < 128) {\n"
        "                sssvObsParticleIds3 |= 1u << ((unsigned int)D_803D6120.particles[sssvObsParticleIndex].id - 96u);\n"
        "            }\n"
        "            if (D_803D6120.particles[sssvObsParticleIndex].id == 0x23) {\n"
        "                sssvObsParticles35++;\n"
        "                sssvObsColorR = (unsigned int)((D_803D6120.particles[sssvObsParticleIndex].primaryColor >> 11) & 0x1Fu);\n"
        "                sssvObsColorG = (unsigned int)((D_803D6120.particles[sssvObsParticleIndex].primaryColor >> 6) & 0x1Fu);\n"
        "                sssvObsColorB = (unsigned int)((D_803D6120.particles[sssvObsParticleIndex].primaryColor >> 1) & 0x1Fu);\n"
        "                if ((sssvObsColorR >= 24u) && (sssvObsColorG <= 8u) && (sssvObsColorB <= 8u)) {\n"
        "                    sssvObsP35Red++;\n"
        "                } else if ((sssvObsColorG >= 24u) && (sssvObsColorR <= 8u) && (sssvObsColorB <= 8u)) {\n"
        "                    sssvObsP35Green++;\n"
        "                } else if ((sssvObsColorB >= 24u) && (sssvObsColorR <= 8u) && (sssvObsColorG <= 8u)) {\n"
        "                    sssvObsP35Blue++;\n"
        "                } else {\n"
        "                    sssvObsP35Other++;\n"
        "                }\n"
        "                if (D_803D6120.particles[sssvObsParticleIndex].envColor != D_803D6120.particles[sssvObsParticleIndex].primaryColor) {\n"
        "                    sssvObsP35EnvBad++;\n"
        "                }\n"
        "            } else {\n"
        "                sssvObsParticlesOther++;\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "\n"
        "    sssv_native_scene_observe_overlay2(\n"
        "        (const void *)gFrameContextPtr->framebuffer,\n"
        "        (unsigned int)gGameState.level,\n"
        "        (unsigned int)gOverlayState,\n"
        "        (unsigned int)D_80152E90,\n"
        "        (unsigned int)gLevelProgress,\n"
        "        (unsigned int)gInputMode,\n"
        "        (unsigned int)gAttractModeState,\n"
        "        (unsigned int)gCameraUiState,\n"
        "        (unsigned int)gOverlayMenuState.unk0,\n"
        "        (unsigned int)gInitialisationState,\n"
        "        (unsigned int)D_803C0426,\n"
        "        sssvObsMenuFlow,\n"
        "        sssvObsMenuScreen,\n"
        "        sssvObsMenuAnim,\n"
        "        sssvObsMenuSub,\n"
        "        sssvObsMenuChoice,\n"
        "        sssvObsBank,\n"
        "        sssvObsCurLevel,\n"
        "        sssvObsLevelReady,\n"
        "        sssvObsLoadedLevel,\n"
        "        sssvObsAnimals,\n"
        "        sssvObsPlayerOk,\n"
        "        sssvObsPlayerId,\n"
        "        sssvObsPlayerX,\n"
        "        sssvObsPlayerY,\n"
        "        sssvObsPlayerZ,\n"
        "        sssvObsPlayerHeading,\n"
        "        sssvObsPlayerHealth,\n"
        "        sssvObsPlayerMove,\n"
        "        sssvObsPlayerState,\n"
        "        sssvObsPlayerCanMove,\n"
        "        sssvObsPad,\n"
        "        sssvObsGameA,\n"
        "        sssvObsGameB,\n"
        "        sssvObsGameLr,\n"
        "        sssvObsGameDpad,\n"
        "        sssvObsStickX,\n"
        "        sssvObsStickY,\n"
        "        sssvObsGameplayTick,\n"
        "        sssvObsTasks,\n"
        "        sssvObsPowercells,\n"
        "        sssvObsObjects,\n"
        "        sssvObsParticles,\n"
        "        sssvObsFadeState,\n"
        "        sssvObsFadeId,\n"
        "        sssvObsFadeStep,\n"
        "        sssvObsFadeTimer,\n"
        "        sssvObsCamId,\n"
        "        sssvObsCamMode,\n"
        "        sssvObsCamArea,\n"
        "        sssvObsCamCell,\n"
        "        sssvObsCamX,\n"
        "        sssvObsCamY,\n"
        "        sssvObsCamZ,\n"
        "        sssvObsCamMask,\n"
        "        sssvObsXluEnabled,\n"
        "        sssvObsXluDl,\n"
        "        sssvObsParticles35,\n"
        "        sssvObsParticlesOther,\n"
        "        sssvObsParticleIds0,\n"
        "        sssvObsParticleIds1,\n"
        "        sssvObsParticleIds2,\n"
        "        sssvObsParticleIds3,\n"
        "        sssvObsP35Red,\n"
        "        sssvObsP35Green,\n"
        "        sssvObsP35Blue,\n"
        "        sssvObsP35Other,\n"
        "        sssvObsP35EnvBad);\n"
    )
    text = _replace_count(text, old, new, 1, "overlay2 scene observe call")
    # Capture water/fog state after the same-frame transition and animation
    # updates that the renderer consumes, not from the function-entry snapshot.
    post_update_old = (
        "        if (gWaterAnimState.unk20F == 0) {\n"
        "            // process collision map\n"
        "            func_8029726C_6A891C(D_803C0740);\n"
        "            func_80296C8C_6A833C(D_803C0740);\n"
        "        }\n"
    )
    post_update_new = (
        post_update_old +
        "        sssvObsWaterTileX = (int)D_803F2D50.waterTileX;\n"
        "        sssvObsWaterTileZ = (int)D_803F2D50.waterTileZ;\n"
        "        sssvObsWaterTileW = (int)D_803F2D50.waterTileWidth;\n"
        "        sssvObsWaterTileD = (int)D_803F2D50.waterTileDepth;\n"
        "        sssvObsWaterMode = (int)D_803F2D50.waterMode;\n"
        "        sssvObsWaterFrame = (int)gWaterAnimState.textureFrame;\n"
        "        sssvObsWaterBlend = (int)gWaterAnimState.textureBlend;\n"
        "        sssvObsWaterPhase = (int)gWaterAnimState.unk204;\n"
        "        sssvObsWaterScroll = (int)gWaterAnimState.unk20C;\n"
        "        sssvObsWaterTick = (int)gWaterAnimState.unk20F;\n"
        "        sssvObsWaterVisible = (unsigned int)((gCameraVisibilityMask[0] & 0x20) != 0);\n"
        "        sssvObsFogMin = (int)gFogState.min;\n"
        "        sssvObsFogMax = (int)gFogState.max;\n"
        "        sssvObsFogR = (int)gFogState.r;\n"
        "        sssvObsFogG = (int)gFogState.g;\n"
        "        sssvObsFogB = (int)gFogState.b;\n"
        "        sssv_native_scene_observe_water(\n"
        "            (const void *)gFrameContextPtr->framebuffer,\n"
        "            sssvObsWaterTileX,\n"
        "            sssvObsWaterTileZ,\n"
        "            sssvObsWaterTileW,\n"
        "            sssvObsWaterTileD,\n"
        "            sssvObsWaterMode,\n"
        "            sssvObsWaterFrame,\n"
        "            sssvObsWaterBlend,\n"
        "            sssvObsWaterPhase,\n"
        "            sssvObsWaterScroll,\n"
        "            sssvObsWaterTick,\n"
        "            sssvObsWaterVisible,\n"
        "            sssvObsFogMin,\n"
        "            sssvObsFogMax,\n"
        "            sssvObsFogR,\n"
        "            sssvObsFogG,\n"
        "            sssvObsFogB);\n"
    )
    text = _replace_count(text, post_update_old, post_update_new, 1,
                          "overlay2 post-update water observe")
    # Bracket the level-frame starfield dispatcher with read-only
    # per-frame projection counters and capture the full camera visibility
    # word/background mode after setup_world_perspective updated it. Existing
    # observe_overlay2 arguments and legacy cam_mask semantics stay unchanged.
    dispatch_old = (
        "        func_802B3EC0_6C5570(&gMainDL, ((gCameraVisibilityMask[0] & 0xC0) >> 6), "
        "D_803F2C3C, D_803F2C40, "
        "gAnimalState.animals[gCurrentAnimalIndex].animal->position.xPos.h, "
        "gAnimalState.animals[gCurrentAnimalIndex].animal->position.zPos.h);\n"
    )
    dispatch_new = (
        "        sssv_native_scene_starfield_frame_begin();\n" +
        dispatch_old +
        "        sssv_native_scene_observe_starfield(\n"
        "            (const void *)gFrameContextPtr->framebuffer,\n"
        "            (unsigned int)(gCameraVisibilityMask[0] & 0xFFFFu),\n"
        "            (int)D_803F2C6D,\n"
        "            (int)D_803F2C6C,\n"
        "            (int)(((gCameraId >= 0) && (gCameraId < 2)) ? "
        "gCameras[gCameraId].modeId : 0),\n"
        "            (unsigned int)((D_803F2C6D < 128u) ? "
        "D_803A7114_7B87C4[D_803F2C6D].unk4 : 0u));\n"
    )
    text = _replace_count(text, dispatch_old, dispatch_new, 1,
                          "overlay2 starfield dispatcher observer")
    return text


def transform_starfield_observe(text):
    """Read-only camera/starfield projection instrumentation.

    Inserts only observer calls into pinned sssv/starfield.c; no game state is
    written and no original line is modified. Exact unique anchors fail closed
    on drift, duplication or an already-transformed source.
    """
    ensure("sssv_native_scene_starfield_candidate();" not in text,
           "starfield observe is already transformed")
    text = _replace_count(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_scene_observe.h"\n',
        1,
        "starfield scene header",
    )
    text = _replace_count(
        text,
        "void func_802B3FAC_6C565C(void) {\n    s16 i;\n",
        "void func_802B3FAC_6C565C(void) {\n    s16 i;\n"
        "    sssv_native_scene_starfield_init();\n",
        1,
        "starfield init observer",
    )
    text = _replace_count(
        text,
        "void func_802B3EC0_6C5570(Gfx **dl, s16 arg1, f32 arg2, f32 arg3, "
        "f32 arg4, f32 arg5) {\n"
        "    D_803A05C0_7B1C70 = 1 - D_803A05C0_7B1C70;\n",
        "void func_802B3EC0_6C5570(Gfx **dl, s16 arg1, f32 arg2, f32 arg3, "
        "f32 arg4, f32 arg5) {\n"
        "    sssv_native_scene_starfield_dispatch((int)arg1);\n"
        "    D_803A05C0_7B1C70 = 1 - D_803A05C0_7B1C70;\n",
        1,
        "starfield dispatcher observer",
    )
    text = _replace_count(
        text,
        "    s16 temp_s6;\n\n    gDPSetPrimDepth((*dl)++, 0, 0);\n",
        "    s16 temp_s6;\n\n"
        "    sssv_native_scene_starfield_producer();\n"
        "    gDPSetPrimDepth((*dl)++, 0, 0);\n",
        1,
        "starfield producer observer",
    )
    text = _replace_count(
        text,
        "    temp_f12 = arg1 / 65536.0;\n",
        "    sssv_native_scene_starfield_candidate();\n"
        "    temp_f12 = arg1 / 65536.0;\n",
        1,
        "starfield candidate observer",
    )
    text = _replace_count(
        text,
        "    if (temp_f0 <= -3.0) {\n",
        "    sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_DEPTH, "
        "(unsigned int)(temp_f0 <= -3.0));\n"
        "    if (temp_f0 <= -3.0) {\n",
        1,
        "starfield depth observer",
    )
    text = _replace_count(
        text,
        "        if (xl > 0.0) {\n",
        "        sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_NDC, "
        "(unsigned int)(xl > 0.0));\n"
        "        if (xl > 0.0) {\n",
        1,
        "starfield ndc observer",
    )
    text = _replace_count(
        text,
        "            if (phi_f2 > 0.0f) {\n",
        "            sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_PHI, "
        "(unsigned int)(phi_f2 > 0.0f));\n"
        "            if (phi_f2 > 0.0f) {\n",
        1,
        "starfield phi observer",
    )
    text = _replace_count(
        text,
        "                if ((xl < xh) && (yl < yh)) {\n",
        "                sssv_native_scene_starfield_gate(SSSV_NATIVE_STAR_GATE_RECT, "
        "(unsigned int)((xl < xh) && (yl < yh)));\n"
        "                if ((xl < xh) && (yl < yh)) {\n",
        1,
        "starfield rect observer",
    )
    text = _replace_count(
        text,
        "                    if ((xl < (gScreenWidth * 4)) && (yl < 960.0f) && "
        "(xh > 0.0f) && (yh > 0.0f)) {\n",
        "                    sssv_native_scene_starfield_gate("
        "SSSV_NATIVE_STAR_GATE_BOUNDS, (unsigned int)((xl < (gScreenWidth * 4)) && "
        "(yl < 960.0f) && (xh > 0.0f) && (yh > 0.0f)));\n"
        "                    if ((xl < (gScreenWidth * 4)) && (yl < 960.0f) && "
        "(xh > 0.0f) && (yh > 0.0f)) {\n",
        1,
        "starfield bounds observer",
    )
    text = _replace_count(
        text,
        "                        gSPScisTextureRectangle(\n",
        "                        sssv_native_scene_starfield_emit();\n"
        "                        gSPScisTextureRectangle(\n",
        1,
        "starfield emit observer",
    )
    return text


def transform_framebuffer_consumer_overlay1_63C310(text):
    """Synchronize the source game framebuffer before the original title copy.

    func_80298F1C_63C5BC is called from both state-3 transition paths (START
    and title timeout). The host call fills arg0 with the last presented N64
    framebuffer before the original 10x8 tiled copy runs unchanged.
    """
    text = _replace_count(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_framebuffer.h"\n',
        1,
        "overlay1_63C310 framebuffer header",
    )
    old = (
        "    src = arg0;\n"
        "    dst = arg1;\n"
        "\n"
        "    spE = 8;\n"
    )
    new = (
        "    src = arg0;\n"
        "    dst = arg1;\n"
        "\n"
        "    sssv_native_framebuffer_sync_consumer((void *)src);\n"
        "\n"
        "    spE = 8;\n"
    )
    return _replace_count(text, old, new, 1,
                          "overlay1_63C310 framebuffer consumer sync")


def transform_framebuffer_consumer_thread6(text):
    """Synchronize the source plane before the original overlay fade copy."""
    text = _replace_count(
        text,
        "#include <ultra64.h>\n",
        "#include <ultra64.h>\n#include \"sssvnx_framebuffer.h\"\n",
        1,
        "thread6 framebuffer header",
    )
    old = (
        "            func_8012A400();\n"
        "            memcpy_sssv(gFrameContext[D_80152EB8].framebuffer, "
        "gFrameContext[D_80152EB8 ^ 1].framebuffer, sizeof(gFramebuffer[0]));\n"
    )
    new = (
        "            func_8012A400();\n"
        "            sssv_native_framebuffer_sync_consumer((void *)"
        "gFrameContext[D_80152EB8].framebuffer);\n"
        "            memcpy_sssv(gFrameContext[D_80152EB8].framebuffer, "
        "gFrameContext[D_80152EB8 ^ 1].framebuffer, sizeof(gFramebuffer[0]));\n"
    )
    return _replace_count(text, old, new, 1,
                          "thread6 framebuffer fade consumer sync")


def transform_framebuffer_consumer_overlay2(text):
    """Synchronize source planes before the two overlay-2 CPU consumers."""
    text = _replace_count(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n#include "sssvnx_framebuffer.h"\n',
        1,
        "overlay2 framebuffer header",
    )
    old_pause = (
        "            func_8012A400();\n"
        "            // copy framebuffer?\n"
        "            func_803925D0_7A3C80((u16*)D_8020428C->framebuffer, "
        "D_800BA760 + 0xb2e0);\n"
    )
    new_pause = (
        "            func_8012A400();\n"
        "            // copy framebuffer?\n"
        "            sssv_native_framebuffer_sync_consumer((void *)"
        "D_8020428C->framebuffer);\n"
        "            func_803925D0_7A3C80((u16*)D_8020428C->framebuffer, "
        "D_800BA760 + 0xb2e0);\n"
    )
    text = _replace_count(text, old_pause, new_pause, 1,
                          "overlay2 pause background consumer sync")
    old_swap = (
        "        func_8012A400(); // receive some messages?\n"
        "        // swap frame buffer\n"
        "        memcpy_sssv(\n"
    )
    new_swap = (
        "        func_8012A400(); // receive some messages?\n"
        "        // swap frame buffer\n"
        "        sssv_native_framebuffer_sync_consumer((void *)"
        "gFrameContext[D_80152EB8].framebuffer);\n"
        "        memcpy_sssv(\n"
    )
    return _replace_count(text, old_swap, new_swap, 1,
                          "overlay2 mission brief swap consumer sync")


def transform_thread6_diag(text):
    """Inject diagnostics-only guest-state observation into thread6.c.

    Reports the actual gOverlayState, selected overlay id, intro flags and the
    load_overlay enter/return pair through the atomic snapshot hook.  Pure
    diagnostic staging; production staging never calls this transform.
    """
    guard = "defined(SSSVNX_NATIVE_DIAGNOSTIC) && SSSVNX_NATIVE_DIAGNOSTIC"
    text = _replace_count(
        text,
        "extern void sssv_native_overlay_frame(s8 overlay_id);\n",
        "extern void sssv_native_overlay_frame(s8 overlay_id);\n"
        "#if %s\n"
        "extern void sssv_native_diag_guest_state(unsigned int source, unsigned int event,\n"
        "                                           unsigned int frame, int level,\n"
        "                                           int overlay_state, int overlay_id,\n"
        "                                           int e98, int c0426, int c042a,\n"
        "                                           int init_state, int input_mode,\n"
        "                                           int attract, int level_progress);\n"
        "#endif\n" % guard,
        1,
        "thread6 diagnostic guest declaration",
    )
    text = _replace_count(
        text,
        "    while (TRUE) {\n"
        "        if ((gOverlayState != 2) && (gOverlayState != 1) && (gOverlayState != 5) && (gOverlayState != 8)) {\n",
        "    static unsigned int sssvDiagThread6Loop = 0;\n"
        "    while (TRUE) {\n"
        "#if %s\n"
        "        sssvDiagThread6Loop++;\n"
        "        sssv_native_diag_guest_state(2u, 0u, sssvDiagThread6Loop, -1,\n"
        "            (int)gOverlayState, (int)D_80152E90, (int)D_80152E98,\n"
        "            (int)D_80152E9C, (int)D_80152EBC,\n"
        "            0, 0, (int)gAttractModeState, 0);\n"
        "#endif\n"
        "        if ((gOverlayState != 2) && (gOverlayState != 1) && (gOverlayState != 5) && (gOverlayState != 8)) {\n" % guard,
        1,
        "thread6 loop diagnostic",
    )
    for assignment, state in (("gOverlayState = 5;", 5),
                              ("gOverlayState = 2;", 2),
                              ("gOverlayState = 8;", 8)):
        text = _replace_count(
            text,
            "                " + assignment + "\n",
            "                " + assignment + "\n"
            "#if %s\n"
            "                sssv_native_diag_guest_state(2u, 3u, sssvDiagThread6Loop, -1,\n"
            "                    (int)gOverlayState, (int)D_80152E90, (int)D_80152E98,\n"
            "                    (int)D_80152E9C, (int)D_80152EBC,\n"
            "                    0, 0, (int)gAttractModeState, 0);\n"
            "#endif\n" % guard,
            1,
            "thread6 overlay state %d diagnostic" % state,
        )
    text = _replace_count(
        text,
        "            load_overlay(D_80152E90);\n",
        "#if %s\n"
        "            sssv_native_diag_guest_state(2u, 1u, sssvDiagThread6Loop, -1,\n"
        "                (int)gOverlayState, (int)D_80152E90, (int)D_80152E98,\n"
        "                (int)D_80152E9C, (int)D_80152EBC,\n"
        "                0, 0, (int)gAttractModeState, 0);\n"
        "#endif\n"
        "            load_overlay(D_80152E90);\n"
        "#if %s\n"
        "            sssv_native_diag_guest_state(2u, 2u, sssvDiagThread6Loop, -1,\n"
        "                (int)gOverlayState, (int)D_80152E90, (int)D_80152E98,\n"
        "                (int)D_80152E9C, (int)D_80152EBC,\n"
        "                0, 0, (int)gAttractModeState, 0);\n"
        "#endif\n" % (guard, guard),
        1,
        "thread6 load_overlay diagnostic",
    )
    text = _guest_diag_include(text, "core/thread6.c")

    def sync_marker(stage_macro, tag, loop_expr):
        return (
            "#if %s\n"
            "        sssv_native_diag_guest_checkpoint(\n"
            "            %s, 0u, (unsigned long long)(%s), %d,\n"
            "            (long long)D_80152EBC, (long long)D_80204292,\n"
            "            (long long)D_80152E9C, (long long)gOverlayState,\n"
            "            (long long)D_80152E90, (long long)gControllerConnected,\n"
            "            (long long)D_80152E98);\n"
            "#endif\n" % (guard, stage_macro, loop_expr, tag)
        )

    text = insert_before_once(
        text,
        "                osSendMesg(&D_80291060, D_80291054, OS_MESG_BLOCK);\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_SYNC", 1, "sssvDiagThread6Loop"),
        "thread6 send enter diagnostic",
    )
    text = insert_after_once(
        text,
        "                osSendMesg(&D_80291060, D_80291054, OS_MESG_BLOCK);\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_SYNC", 2, "sssvDiagThread6Loop"),
        "thread6 send return diagnostic",
    )
    text = insert_before_once(
        text,
        "                osRecvMesg(&D_80291078, D_80291054, OS_MESG_BLOCK);\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_SYNC", 3, "sssvDiagThread6Loop"),
        "thread6 recv enter diagnostic",
    )
    text = insert_after_once(
        text,
        "                osRecvMesg(&D_80291078, D_80291054, OS_MESG_BLOCK);\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_SYNC", 4, "sssvDiagThread6Loop"),
        "thread6 recv return diagnostic",
    )
    text = _replace_count(
        text,
        "void thread7(void) {\n"
        "    FrameContext *temp_a0;\n"
        "    s16 i;\n",
        "void thread7(void) {\n"
        "    FrameContext *temp_a0;\n"
        "    s16 i;\n"
        "#if %s\n"
        "    unsigned long long sssvDiagThread7Loop = 0ull;\n"
        "#endif\n" % guard,
        1,
        "thread7 diagnostic loop counter",
    )
    text = insert_before_once(
        text,
        "        osRecvMesg(&D_80291060, D_80291054, OS_MESG_BLOCK);\n",
        "#if %s\n"
        "        ++sssvDiagThread7Loop;\n"
        "#endif\n" % guard
        + sync_marker("SSSV_DIAG_STAGE_GUEST_THREAD7_SYNC", 1,
                      "sssvDiagThread7Loop"),
        "thread7 recv enter diagnostic",
    )
    text = insert_after_once(
        text,
        "        osRecvMesg(&D_80291060, D_80291054, OS_MESG_BLOCK);\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_THREAD7_SYNC", 2,
                    "sssvDiagThread7Loop"),
        "thread7 recv return diagnostic",
    )
    text = insert_before_once(
        text,
        "        osWritebackDCacheAll();\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_THREAD7_SYNC", 3,
                    "sssvDiagThread7Loop"),
        "thread7 frame return diagnostic",
    )
    text = insert_before_once(
        text,
        "        osSendMesg(&D_80291078, D_80291054, OS_MESG_BLOCK);\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_THREAD7_SYNC", 4,
                    "sssvDiagThread7Loop"),
        "thread7 send enter diagnostic",
    )
    text = insert_after_once(
        text,
        "        osSendMesg(&D_80291078, D_80291054, OS_MESG_BLOCK);\n",
        sync_marker("SSSV_DIAG_STAGE_GUEST_THREAD7_SYNC", 5,
                    "sssvDiagThread7Loop"),
        "thread7 send return diagnostic",
    )
    return text


TEXT_LEVEL_CALL = ("load_level_text_data(gEepromGlobal.language, "
                   "D_803F7DA8.currentLevel, D_803F3330, D_803F34C0);")
TEXT_MENU32_CALL = ("load_level_text_data(gEepromGlobal.language, 32, "
                    "(u16*)D_8022E3F0.messages, D_8022E3F0.data);")
TEXT_OV1_6384_CALL = ("load_level_text_data(gEepromGlobal.language, 33, "
                      "D_8022E3F0.messages, D_8022E3F0.data);")
TEXT_OV1_63C_CALL = ("load_level_text_data(lang, 32, "
                     "D_8022E3F0.messages, D_8022E3F0.data);")


def transform_text_loader(text):
    """Parameterize the shared text loader capacities through decode/RNC paths."""
    text = replace_once(
        text,
        '#include "common.h"\n',
        '#include "common.h"\n\n#include "sssvnx_text.h"\nextern u8 fontbuffer[57008];\n',
        "main_78F0 text include")
    text = replace_once(text, "_fontbufferSegmentStart", "fontbuffer",
                        "fontbuffer start")
    old_locals = (
        "s16 load_level_text_data(s16 language, s16 level, u16 *msg_offsets, s16 *dst) {\n"
        "    s16 copied;\n"
        "    s16 msg_length;\n"
        "    s16 i;\n"
        "    s16 *src;\n"
        "    s16 num_msgs;\n"
        "    LangRomData *lang;\n"
        "    u8 *src2;\n")
    new_locals = (
        "s16 load_level_text_data(s16 language, s16 level, u16 *msg_offsets, s16 *dst, s16 msg_offsets_count, s16 data_capacity) {\n"
        "    LangRomData *lang;\n")
    text = replace_once(text, old_locals, new_locals,
                        "bounded big-endian language decode locals")
    old_body = (
        "    lang = (LangRomData*)&D_80154500[level + level];\n"
        "    dma_read(lang->start, D_8022E3F0.scratch, lang->end - lang->start);\n"
        "    UnpackRNC(D_8022E3F0.scratch, D_80235410);\n"
        "\n"
        "    src2 = D_80235410;\n"
        "    src2 += ((s32*)src2)[language];\n"
        "    memcpy_sssv(src2, D_8022E3F0.scratch, 12000);\n"
        "\n"
        "    // first item is the number of messages\n"
        "    num_msgs = D_8022E3F0.numMsgs;\n"
        "    src = (s16*)&D_8022E3F0.scratch[2];\n"
        "\n"
        "    for (i = 0, copied = 0; i < num_msgs; i++) {\n"
        "        // first field is message length (bytes)\n"
        "        msg_length = *src++;\n"
        "        // update offset as end of previous message\n"
        "        msg_offsets[i] = copied;\n"
        "        memcpy_sssv(src, dst + copied, msg_length);\n"
        "        copied += msg_length;\n"
        "        // message length is in bytes but source is characters (i.e. s16s)\n"
        "        src += msg_length / 2;\n"
        "    }\n"
        "\n"
        "    return num_msgs;\n"
        "}\n")
    new_body = (
        "    lang = (LangRomData*)&D_80154500[level + level];\n"
        "    if (msg_offsets_count <= 0 || data_capacity <= 0) {\n"
        "        osSyncPrintf(\"SSSV_NATIVE_TEXT fail reason=capacity\\n\");\n"
        "        sssv_native_text_fail(\"capacity\");\n"
        "        return 0;\n"
        "    }\n"
        "    dma_read(lang->start, D_8022E3F0.scratch, lang->end - lang->start);\n"
        "    if (UnpackRNC((RNC_fileptr)D_8022E3F0.scratch, D_80235410) != 0) {\n"
        "        s16 text_i;\n"
        "        for (text_i = 0; text_i < msg_offsets_count; text_i++) {\n"
        "            msg_offsets[text_i] = 0;\n"
        "        }\n"
        "        dst[0] = EOM;\n"
        "        osSyncPrintf(\"SSSV_NATIVE_TEXT fail reason=rnc\\n\");\n"
        "        sssv_native_text_fail(\"rnc\");\n"
        "        return 0;\n"
        "    }\n"
        "\n"
        "    {\n"
        "        char reason[32];\n"
        "        s16 decoded;\n"
        "        decoded = (s16)sssv_native_decode_language(\n"
        "            D_80235410, sizeof(D_80235410), (int)language,\n"
        "            (u8 *)D_8022E3F0.scratch, sizeof(D_8022E3F0.scratch),\n"
        "            msg_offsets, (size_t)msg_offsets_count, dst, (size_t)data_capacity,\n"
        "            reason, sizeof(reason));\n"
        "        if (decoded < 0) {\n"
        "            osSyncPrintf(\"SSSV_NATIVE_TEXT fail reason=%s\\n\", reason);\n"
        "            sssv_native_text_fail(reason);\n"
        "            return 0;\n"
        "        }\n"
        "        osSyncPrintf(\"SSSV_NATIVE_TEXT language=%d messages=%d\\n\", (int)language,\n"
        "                     (int)decoded);\n"
        "        return decoded;\n"
        "    }\n"
        "}\n")
    return replace_once(text, old_body, new_body, "big-endian language decode")


def transform_text_callers(relative, text):
    """Pass text capacities by destination for all staged language callers."""
    key = relative.replace("\\", "/")
    if not key.startswith("src.us/"):
        key = "src.us/" + key
    if key == "src.us/overlay1_6384F0.c":
        text = _replace_count(
            text, TEXT_OV1_6384_CALL,
            TEXT_OV1_6384_CALL[:-2] + ", 350, 7000);", 1,
            key + " title text capacities")
    elif key == "src.us/overlay1_63C660.c":
        text = _replace_count(
            text, TEXT_OV1_63C_CALL,
            TEXT_OV1_63C_CALL[:-2] + ", 350, 7000);", 1,
            key + " language-select text capacities")
    elif key == "src.us/overlay2_7A0DA0.c":
        text = _replace_count(
            text, TEXT_LEVEL_CALL,
            TEXT_LEVEL_CALL[:-2] + ", 200, 0x1780);", 3,
            key + " level text capacities")
        text = _replace_count(
            text, TEXT_MENU32_CALL,
            TEXT_MENU32_CALL[:-2] + ", 350, 7000);", 2,
            key + " menu text capacities")
    elif key == "src.us/sssv/ui_main_menu.c":
        text = _replace_count(
            text, TEXT_LEVEL_CALL,
            TEXT_LEVEL_CALL[:-2] + ", 200, 0x1780);", 1,
            key + " level text capacities")
    else:
        raise ValueError("unsupported text caller file: " + relative)
    import re
    calls = re.findall(r"load_level_text_data\([^;]*\);", text)
    ensure(calls, key + ": no load_level_text_data call found")
    for call in calls:
        ensure(call.endswith(", 200, 0x1780);") or call.endswith(", 350, 7000);"),
               key + ": unpatched load_level_text_data call: " + call)
    return text


def verify_text_destinations(sssv):
    """Fail staging if the overlay-2 destination declarations drift."""
    path = os.path.join(sssv, "src.us", "sssv", "animals", "scorpion.c")
    with open(path, encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    ensure("u16  D_803F3330[200];" in text,
           "scorpion.c D_803F3330[200] declaration drifted")
    ensure("s16  D_803F34C0[0x1780];" in text,
           "scorpion.c D_803F34C0[0x1780] declaration drifted")
    ensure("u16  D_803F3330[200];" in text and "s16  D_803F34C0[0x1780];" in text,
           "overlay-2 text destinations missing")


def transform_overlay2_base(relative, text):
    """Remove only the outer OS_K0_TO_PHYSICAL wrapper at the two unlinked BASE sites."""
    key = relative.replace("\\", "/")
    if key.startswith("src.us/"):
        key = key[len("src.us/"):]
    sprite_base_old = ("gSPSprite2DBase((*dl)++, "
                       "OS_K0_TO_PHYSICAL(&gDisplayListContext->sprites["
                       "gDisplayListContext->usedSprites]));")
    sprite_base_new = ("gSPSprite2DBase((*dl)++, "
                       "&gDisplayListContext->sprites[gDisplayListContext->usedSprites]);")
    if key == "overlay2_7A0DA0.c":
        signature = ("void func_803962EC_7A799C(Gfx **dl, s16 p_screen_x, "
                     "s16 p_screen_y, s16 arg3, s16 arg4, u8* img, u16 width, u16 height) {")
        text = replace_once_in_function(
            text, signature, sprite_base_old, sprite_base_new,
            "overlay2_7A0DA0.c: Sprite2D BASE live descriptor")
        ensure("gSPSprite2DDraw((*dl)++, p_screen_x, p_screen_y);" in text,
               "overlay2_7A0DA0.c coordinate units drifted")
        ensure("(f32)(((f32)width  / (((f32)arg3 - (f32)p_screen_x) * 0.25)) * 1024)" in text,
               "overlay2_7A0DA0.c scale units drifted")
    elif key == "sssv/ui_main_menu.c":
        signature = ("void func_8039C834_7ADEE4(Gfx **dl, u8 *src, u16 width, "
                     "u16 height, f32 scale_x, f32 scale_y, u8 flip_x, u8 flip_y, "
                     "u16 p_screen_x, u16 p_screen_y) {")
        text = replace_once_in_function(
            text, signature, sprite_base_old, sprite_base_new,
            "ui_main_menu.c: Sprite2D BASE live descriptor")
        ensure("gSPSprite2DDraw((*dl)++, p_screen_x * 4, p_screen_y * 4);" in text,
               "ui_main_menu.c coordinate units drifted")
        ensure("gSPSprite2DScaleFlip((*dl)++, 1024.0f / scale_x, 1024.0f / scale_y, flip_x, flip_y);" in text,
               "ui_main_menu.c scale units drifted")
    else:
        raise ValueError("unsupported BASE wrapper file: " + relative)
    ensure("OS_K0_TO_PHYSICAL" not in text,
           key + " still contains OS_K0_TO_PHYSICAL after staging")
    ensure(text.count("gSPSprite2DBase(") == 1,
           key + " must contain exactly one gSPSprite2DBase call")
    return text


def transform_dan_header(text):
    """Make dan.h's rig extern declarations scalar like the real definitions."""
    pattern = re.compile(
        r"^extern RigAnimation (D_[0-9A-Fa-f]{8}_[0-9A-Fa-f]{6})\[\];$", re.M)
    names = pattern.findall(text)
    if len(names) != 33:
        raise ValueError("dan.h RigAnimation array extern count %d != 33" % len(names))
    if len(set(names)) != 33:
        raise ValueError("dan.h duplicate RigAnimation extern names")
    transformed = pattern.sub(r"extern RigAnimation \1;", text)
    if re.search(r"^extern RigAnimation [A-Za-z0-9_]+\[\];$", transformed, re.M):
        raise ValueError("dan.h still has an array RigAnimation extern")
    # Scalar objects do not decay to pointers; the ClipData table must take
    # their address now that declarations match the scalar definitions.
    marker = "ClipData D_803B7000_7C86B0[33] = {"
    if marker not in transformed:
        raise ValueError("dan.h ClipData table missing")
    head, tail = transformed.split(marker, 1)
    if "};" not in tail:
        raise ValueError("dan.h ClipData table is unterminated")
    block, rest = tail.split("};", 1)
    replaced = 0
    for name in names:
        block, count = re.subn(
            r"(?<![A-Za-z0-9_&])" + re.escape(name) + r"(?![A-Za-z0-9_])",
            "&" + name, block)
        if count != 1:
            raise ValueError(
                "dan.h ClipData reference count for %s is %d, expected 1" %
                (name, count))
        replaced += count
    if replaced != 33:
        raise ValueError("dan.h ClipData table replaced %d rig refs, expected 33" % replaced)
    return head + marker + block + "};" + rest


def transform_707310_d52e8_tail(text):
    """Preserve the original N64 big-endian over-read of D52E8[18]/[19]."""
    old_externs = (
        "extern u8   D_803A52D0_7B6980;\n"
        "extern s16  D_803A52D4_7B6984; // a struct in ESA?\n"
        "extern s32  D_803A52E8_7B6998[];\n"
        "extern s16  D_803A5330_7B69E0;")
    new_externs = old_externs + (
        "\n\n/* sssv-nx N04: original N64 BE reads at D52E8[18]/[19] crossed into\n"
        "   the following mutable s16 counter and zero padding. */\n"
        "static s32 sssvnx_d52e8_word(s16 i) {\n"
        "    if (i < 18) {\n"
        "        return D_803A52E8_7B6998[i];\n"
        "    }\n"
        "    if (i == 18) {\n"
        "        return (s32)((u32)(u16)D_803A5330_7B69E0 << 16);\n"
        "    }\n"
        "    return 0;\n"
        "}")
    if text.count(old_externs) != 1:
        raise ValueError("overlay2_707310.c extern block count %d != 1" %
                         text.count(old_externs))
    text = text.replace(old_externs, new_externs, 1)
    replacements = (
        ("(D_803A52E8_7B6998[i*2] * arg0->unk40) >> 0xB,",
         "(sssvnx_d52e8_word((s16)(i*2)) * arg0->unk40) >> 0xB,"),
        ("(D_803A52E8_7B6998[i*2+1] * arg0->unk40) >> 0xB,",
         "(sssvnx_d52e8_word((s16)(i*2+1)) * arg0->unk40) >> 0xB,"),
    )
    for old, new in replacements:
        if text.count(old) != 1:
            raise ValueError("overlay2_707310.c D52E8 access count %d != 1" %
                             text.count(old))
        text = text.replace(old, new, 1)
    if "D_803A52E8_7B6998[i*2" in text:
        raise ValueError("overlay2_707310.c still indexes D52E8 directly")
    return text


def transform_6dca10_particle_alias(text):
    """Replace the interior D_803A231C symbol with its typed struct099 field."""
    old_decl = ("// s16 D_803A231C_7B39CC = 0x26;\n"
                "extern s16 D_803A231C_7B39CC;")
    new_decl = ("/* sssv-nx N04: the former 0x7B39CC symbol is record 25's\n"
                "   unk4 field inside D_803A20C0_7B3770 (value 0x26). */")
    if text.count(old_decl) != 1:
        raise ValueError("overlay2_6DCA10.c D_803A231C declaration count %d != 1" %
                         text.count(old_decl))
    text = text.replace(old_decl, new_decl, 1)
    old_use = "particle->unk18 = D_803A231C_7B39CC;"
    new_use = "particle->unk18 = D_803A20C0_7B3770[25].unk4;"
    if text.count(old_use) != 1:
        raise ValueError("overlay2_6DCA10.c D_803A231C use count %d != 1" %
                         text.count(old_use))
    text = text.replace(old_use, new_use, 1)
    if "D_803A231C_7B39CC" in text:
        raise ValueError("overlay2_6DCA10.c still references D_803A231C")
    return text


def transform_audio_native_audiomgr(text):
    """Fail-closed native LP64/big-endian sequence-file adaptations.

    Only applied when --native-audio is selected. The original game logic is
    preserved; the raw ROM seqfile is decoded into a native ALSeqFile and the
    loaded compact sequence bytes are registered with their exact length for
    the bounds-checked CSeq parser. Also inserts bounded read-only
    SFX diagnostics hooks (request/allocation/rejection/expiry counters and
    capped markers) that never change game state, queue ordering, volume,
    pitch, or playback arguments.
    """
    text = replace_once(
        text,
        '#include "sssvnx_address_model.h"\n',
        '#include "sssvnx_address_model.h"\n#include "sssvnx_audio_hooks.h"\n',
        "native audio hooks include",
    )
    text = replace_unique(
        text,
        "    tmp = (D_80286308->seqCount << 3) + 4;",
        "    tmp = (s32)sssvnx_audio_seqfile_size(sssvnx_audio_seqfile_count(_alSeqFileSegmentRomStart));",
        "native seqfile allocation size",
    )
    text = replace_unique(
        text,
        "    maxSeqArrayLen = (D_80286308->seqCount << 3) + 4;",
        "    maxSeqArrayLen = (s16)sssvnx_audio_seqfile_dma_bytes(sssvnx_audio_seqfile_count(_alSeqFileSegmentRomStart));",
        "native seqfile dma size",
    )
    text = replace_unique(
        text,
        "    offset = D_8028630C->seqArray[seqArrayIndex].offset;",
        "    offset = (s32)(uintptr_t)D_8028630C->seqArray[seqArrayIndex].offset;",
        "native seqfile offset width",
    )
    text = replace_unique(
        text,
        "    dma_read(offset, D_80286314[destIndex], length);\n",
        "    dma_read(offset, D_80286314[destIndex], length);\n"
        "    sssv_audio_register_sequence(D_80286314[destIndex], (u32)length);\n",
        "native sequence buffer bounds registration",
    )
    # Read-only SFX event diagnostics (never alter game state or
    # playback arguments; the runtime caps every marker line and only counts).
    text = replace_unique(
        text,
        "        sound.unk0 = D_80154C4C[id];\n"
        "        sound.sndID = id;\n"
        "        sound.sndArrayIndex = arg1;\n",
        "        sssv_audio_note_sfx_request((s32)id, (s32)volume, pitch, (s32)pan);\n"
        "        sound.unk0 = D_80154C4C[id];\n"
        "        sound.sndID = id;\n"
        "        sound.sndArrayIndex = arg1;\n",
        "native SFX request diagnostic (play_sound_effect)",
    )
    text = replace_unique(
        text,
        "        sp50.unk0 = D_80154C4C[id];\n"
        "        sp50.sndID = id;\n"
        "        sp50.unk14 = 0;\n",
        "        sssv_audio_note_sfx_request((s32)id, (s32)volume, D_801546E8[id], 0x40);\n"
        "        sp50.unk0 = D_80154C4C[id];\n"
        "        sp50.sndID = id;\n"
        "        sp50.unk14 = 0;\n",
        "native SFX request diagnostic (func_80132F70)",
    )
    text = replace_unique(
        text,
        "        if (!(sp50.sndPitch > 2.0f)) {\n"
        "            sp50.object = NULL;\n",
        "        if (sp50.sndPitch > 2.0f) {\n"
        "            sssv_audio_note_sfx_rejected((s32)id, \"pitch-range\");\n"
        "        } else {\n"
        "            sp50.object = NULL;\n",
        "native SFX pitch-range rejection diagnostic (func_80132F70)",
    )
    text = replace_unique(
        text,
        "            sound->sndSlot = alSndpAllocate(D_80286310, inst->soundArray[sound->sndArrayIndex]);\n"
        "            if (sound->sndSlot >= 0) {\n",
        "            sound->sndSlot = alSndpAllocate(D_80286310, inst->soundArray[sound->sndArrayIndex]);\n"
        "            if (sound->sndSlot < 0) {\n"
        "                sssv_audio_note_sfx_rejected((s32)sound->sndID, \"sndp-allocate\");\n"
        "            }\n"
        "            if (sound->sndSlot >= 0) {\n",
        "native SFX allocation rejection diagnostic",
    )
    text = replace_unique(
        text,
        "                alSndpSetVol(D_80286310, volume);\n"
        "                alSndpSetFXMix(D_80286310, D_80155178);\n"
        "                alSndpPlay(D_80286310);\n"
        "                sound->sndState = 9;\n",
        "                alSndpSetVol(D_80286310, volume);\n"
        "                alSndpSetFXMix(D_80286310, D_80155178);\n"
        "                alSndpPlay(D_80286310);\n"
        "                sssv_audio_note_sfx_allocated((s32)sound->sndID, (s32)volume, sound->sndPitch);\n"
        "                sound->sndState = 9;\n",
        "native SFX scheduled diagnostic",
    )
    text = replace_unique(
        text,
        "            if ((D_80241D0E - snd->unk10) >= 16) {\n"
        "                func_801322EC(snd, &D_8028631C, &D_80286320);\n"
        "                goto start;\n",
        "            if ((D_80241D0E - snd->unk10) >= 16) {\n"
        "                sssv_audio_note_sfx_expired((s32)snd->sndID);\n"
        "                func_801322EC(snd, &D_8028631C, &D_80286320);\n"
        "                goto start;\n",
        "native SFX pending-expiry diagnostic",
    )
    text = replace_unique(
        text,
        "                if (((D_80241D0E - snd->unk20) & 0xFFFF) >= 7) {\n"
        "                    if (alSndpGetState(sndp) == 0) {\n"
        "                        alSndpDeallocate(sndp, snd->sndSlot);\n"
        "                        func_801322EC(snd, &D_8028631C, &D_80286320);\n"
        "                    }\n"
        "                }\n",
        "                if (((D_80241D0E - snd->unk20) & 0xFFFF) >= 7) {\n"
        "                    if (alSndpGetState(sndp) == 0) {\n"
        "                        sssv_audio_note_sfx_rejected((s32)snd->sndID, \"not-started-7ticks\");\n"
        "                        alSndpDeallocate(sndp, snd->sndSlot);\n"
        "                        func_801322EC(snd, &D_8028631C, &D_80286320);\n"
        "                    }\n"
        "                }\n",
        "native SFX startup-grace rejection diagnostic",
    )
    return text


def audio_initialise_statement(native_audio):
    """Thread-6 initialise_audio replacement for the selected audio mode."""
    if native_audio:
        return (
            "    initialise_audio((s32 *)&D_80286328);\n"
            "    osSyncPrintf(\"SSSV_NATIVE audio=enabled engine=native-2.0i\\n\");"
        )
    return (
        "    /* N07 deferred: the AL synthesis half is a MIPS libultra_rom.a.\n"
        "       Skipping the initialiser keeps gAudioInitialized == 0, so the\n"
        "       game-facing sound/music/volume calls return early with their\n"
        "       own state intact. See switch/native/src/al_stubs.c. */\n"
        "    osSyncPrintf(\"SSSV_NATIVE audio=disabled reason=n07-deferred\\n\");"
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", required=True)
    parser.add_argument("--stage", required=True)
    parser.add_argument("--pin", required=True)
    parser.add_argument("--repo", required=True)
    parser.add_argument("--overlay2-linked", action="store_true")
    parser.add_argument("--diagnostic", action="store_true",
                        help="stage diagnostics-only markers (never used by production)")
    parser.add_argument("--native-audio", action="store_true",
                        help="enable original game audio initialisation (native 2.0I runtime)")
    parser.add_argument("--overlay2-groups", default="all",
                        help="comma-separated overlay-2 data batches (default all)")
    args = parser.parse_args()
    group_spec = args.overlay2_groups.strip()
    if group_spec in ("", "all"):
        overlay2_groups = ["independent", "particles"]
    else:
        overlay2_groups = [g.strip() for g in group_spec.split(",")]
        ensure(all(overlay2_groups),
               "empty entry in --overlay2-groups")
    for group in overlay2_groups:
        ensure(group in ("independent", "particles"),
               "unknown overlay-2 data group: " + group)

    pin_file = os.path.join(args.sssv, ".git", "HEAD")
    ensure(os.path.isdir(os.path.join(args.sssv, "src.us")), "not an mkst/sssv checkout")
    ensure(os.path.isdir(os.path.join(args.repo, "switch", "native")), "not the sssv-nx repo")

    head = None
    with open(os.path.join(args.sssv, ".git", "HEAD"), encoding="utf-8") as handle:
        value = handle.read().strip()
    if value.startswith("ref: "):
        with open(os.path.join(args.sssv, ".git", value[5:]), encoding="utf-8") as handle:
            head = handle.read().strip()
    else:
        head = value
    ensure(head == args.pin, "pinned checkout is %s, expected %s" % (head, args.pin))

    # The pin must be clean. `git diff --quiet` ignores untracked files because
    # generated .inc.c files are intentionally untracked in the pin.
    import subprocess
    diff = subprocess.run(["git", "-C", args.sssv, "diff", "--ignore-cr-at-eol", "--quiet"])
    ensure(diff.returncode == 0, "pinned checkout has tracked modifications")

    stage = os.path.abspath(args.stage)
    out_root = Path(__file__).resolve().parents[3] / "out"
    out_root = out_root.resolve()
    stage_resolved = Path(stage).resolve()
    ensure(stage_resolved != out_root and stage_resolved.is_relative_to(out_root),
           "stage directory must be a child of %s (got %s); refusing destructive staging outside out/" %
           (out_root, stage_resolved))
    stage = str(stage_resolved)
    if os.path.isdir(stage):
        shutil.rmtree(stage)
    os.makedirs(os.path.join(stage, "include"), exist_ok=True)
    os.makedirs(os.path.join(stage, "src.us"), exist_ok=True)
    verify_text_destinations(args.sssv)

    # --- include tree -------------------------------------------------------
    copy_tree(os.path.join(args.sssv, "include"), os.path.join(stage, "include"))

    variables_path = os.path.join(stage, "include", "variables.us.h")
    with open(variables_path, encoding="utf-8", errors="replace") as handle:
        variables_header = handle.read()
    variables_header = transform_variables_header(variables_header)
    with open(variables_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(variables_header)

    with open(os.path.join(stage, "include", "structs.h"), encoding="utf-8") as handle:
        structs = handle.read()
    structs = transform_pos_little_endian(structs)
    structs = transform_fracint_little_endian(structs)
    structs = transform_cmd61_little_endian(structs)
    structs = transform_cmd77_little_endian(structs)
    structs = replace_once(
        structs,
        "/* 0x28 */ s32 object; // ptr?",
        "/* 0x28 */ uintptr_t object; // full-width opaque sound identity (N04)",
        "Sound.object",
    )
    # The game writes a full LP64 OSScTask through `(OSScTask *)&fc->tasks[idx]`.
    # struct031 was sized for the 32-bit N64 layout (0x78 on this build) while
    # the real OSScTask is 0xA0, so adjacent slots and the display-list block
    # were overwritten. Make the storage exactly one task per slot; the contract
    # translation unit asserts the equality.
    structs = replace_once(
        structs,
        "    /* 0x00000 */ struct031 tasks[12]; // OSScTask_s\n    /* 0x004E0 */ DisplayList dl;",
        "    /* 0x00000 */ u8 tasks[12][0xA0]; // OSScTask storage (160 bytes each on LP64 AArch64)\n"
        "    /* 0x00780 */ DisplayList dl;",
        "FrameContext task storage",
    )
    with open(os.path.join(stage, "include", "structs.h"), "w", encoding="utf-8", newline="\n") as handle:
        handle.write(structs)

    with open(os.path.join(stage, "include", "functions.us.h"), encoding="utf-8") as handle:
        functions = handle.read()
    functions = replace_once(
        functions,
        "void submit_graphics_task(FrameContext *arg0, s32 data_ptr, s32 data_size, s8 type, s32 msg, s32 flags);",
        "void submit_graphics_task(FrameContext *arg0, uintptr_t data_ptr, s32 data_size, s8 type, void *msg, s32 flags);",
        "submit_graphics_task prototype",
    )
    functions = replace_once(
        functions,
        "Sound *get_sound_by_object_and_id(s32 arg0, s16 id);",
        "Sound *get_sound_by_object_and_id(uintptr_t arg0, s16 id);",
        "get_sound_by_object_and_id prototype",
    )
    functions = replace_once(
        functions,
        "void load_level_texture_data(u8 arg0, u8 arg1);",
        "int load_level_texture_data(s16 bank, s16 level);",
        "load_level_texture_data bounded prototype",
    )
    with open(os.path.join(stage, "include", "functions.us.h"), "w", encoding="utf-8", newline="\n") as handle:
        handle.write(functions)

    # N64 Mtx is 64 bytes (s15.16). The SGI header types it as `long`, which is
    # 128 bits... no, 64 bits on LP64, doubling every matrix and breaking
    # gSPMatrix's sizeof(Mtx). Use the same fixed-width type as libultraship's
    # F3DMtx.
    gbi_path = os.path.join(stage, "include", "2.0I", "PR", "gbi.h")
    with open(gbi_path, encoding="utf-8") as handle:
        gbi = handle.read()
    gbi = replace_once(gbi, "typedef long\tMtx_t[4][4];", "typedef s32\tMtx_t[4][4];", "Mtx_t width")
    # Gsetcolor and TexRect also use `unsigned long` for packet words. On LP64
    # that widens one 8-byte packet to 16 bytes (Gsetcolor) and the 16-byte
    # TexRect to 32 bytes. The translator reads 8-byte Gfx packets, so the game
    # and the reader must agree on the original N64 widths.
    gbi = replace_once(
        gbi,
        "\t\tunsigned long\tcolor;",
        "\t\tunsigned int\tcolor;",
        "Gsetcolor.color width",
    )
    gbi = replace_once(
        gbi,
        "    unsigned long w0;\n    unsigned long w1;\n    unsigned long w2;\n    unsigned long w3;",
        "    unsigned int w0;\n    unsigned int w1;\n    unsigned int w2;\n    unsigned int w3;",
        "TexRect word width",
    )
    with open(gbi_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(gbi)

    # `ULONG` is documented as 32-bit in pp.h, but the upstream typedef is
    # `unsigned long`, i.e. 64 bits on LP64. The RNC header offsets (Id 3 +
    # Method 1 + UncompressedSize at 4 + CompressedSize at 8 + 6 reserved)
    # only hold with a 32-bit type; UnpackRNC reads those fields through a
    # pointer cast, so an 8-byte ULONG reads padding instead of the size.
    pp_path = os.path.join(stage, "include", "pp.h")
    with open(pp_path, encoding="utf-8", errors="replace") as handle:
        pp = handle.read()
    pp = replace_once(
        pp,
        "typedef unsigned long  ULONG;       // 32-bits",
        "typedef unsigned int   ULONG;       // 32-bits (LP64-safe; see renderer route)",
        "ULONG width",
    )
    pp = replace_once(
        pp,
        "#define ULONG_MAX 0xFFFFFFFF",
        "#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L\n"
        "_Static_assert(sizeof(ULONG) == 4, \"RNC header requires a 32-bit ULONG\");\n"
        "#endif\n"
        "#define ULONG_MAX 0xFFFFFFFFu",
        "ULONG width assertion",
    )
    with open(pp_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(pp)

    # SEGMENT_OFFSET(a) is `(u32)a & 0x00ffffff` in the original SDK. The game
    # also applies it to host symbols (images and Vtx arrays) before adding a
    # segment base; the masked host address is meaningless. Recover the
    # original 24-bit offset from the registered symbol table instead.
    mbi_path = os.path.join(stage, "include", "2.0I", "PR", "mbi.h")
    with open(mbi_path, encoding="utf-8", errors="replace") as handle:
        mbi = handle.read()
    mbi = replace_once(
        mbi,
        "#define\tSEGMENT_OFFSET(a)\t((unsigned int)(a) & 0x00ffffff)",
        "#include <stdint.h>\n"
        "#include \"sssvnx_gfx_token.h\"\n"
        "/* sssv-nx N04: the operand may be a full-width host symbol. */\n"
        "#undef SEGMENT_OFFSET\n"
        "#define\tSEGMENT_OFFSET(a)\tsssvnx_segment_offset((uintptr_t)(a))",
        "SEGMENT_OFFSET",
    )
    with open(mbi_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(mbi)

    # K0_TO_PHYS is the same class of operand as OS_K0_TO_PHYSICAL: the game
    # applies it to real host objects before putting the result in a display
    # list (fonts, Vtx pools, overlay2 vertex banks). Masking a 64-bit host
    # pointer to 29 bits interns a bogus address; keep the full pointer as a
    # token instead.
    r4300_path = os.path.join(stage, "include", "2.0I", "PR", "R4300.h")
    with open(r4300_path, encoding="utf-8", errors="replace") as handle:
        r4300 = handle.read()
    r4300 = replace_once(
        r4300,
        "#define\tK0_TO_PHYS(x)\t((u32)(x)&0x1FFFFFFF)\t/* kseg0 to physical */",
        "/* sssv-nx N04: preserve the full host pointer as a 32-bit token. */\n"
        "#include \"sssvnx_gfx_token.h\"\n"
        "#undef K0_TO_PHYS\n"
        "#define\tK0_TO_PHYS(x)\t((u32)sssvnx_gfx_token_from_ptr((const void *)(x)))\t/* kseg0 to physical */",
        "K0_TO_PHYS",
    )
    with open(r4300_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(r4300)

    # The project address-model header is copied next to the game headers so
    # quoted includes from common.h and the patched files find it.
    for name in ("sssvnx_gfx_token.h", "sssvnx_address_model.h", "sssvnx_gbi_compat.h",
                 "sssvnx_text.h", "sssvnx_level.h", "sssvnx_scene_observe.h",
                 "sssvnx_framebuffer.h", "sssvnx_mods.h", "sssvnx_widescreen.h",
                 "sssvnx_world_texrect.h"):
        src = os.path.join(args.repo, "switch", "native", "compat", name)
        ensure(os.path.exists(src), "missing project header " + src)
        shutil.copyfile(src, os.path.join(stage, "include", name))

    with open(os.path.join(stage, "include", "common.h"), encoding="utf-8") as handle:
        common = handle.read()
    marker = '#include "states.h"'
    ensure(marker in common, "common.h layout changed")
    common = common.replace(marker, marker + '\n#include "sssvnx_address_model.h"', 1)
    with open(os.path.join(stage, "include", "common.h"), "w", encoding="utf-8", newline="\n") as handle:
        handle.write(common)

    # OS_K0_TO_PHYSICAL must preserve full width; the original macro subtracts
    # 0x80000000 and narrows to u32 before the display-list macro sees it.
    os_path = os.path.join(stage, "include", "2.0I", "PR", "os.h")
    with open(os_path, encoding="utf-8") as handle:
        os_h = handle.read()
    ensure("#define\tOS_K0_TO_PHYSICAL(x)" in os_h or "#define OS_K0_TO_PHYSICAL(x)" in os_h,
           "OS_K0_TO_PHYSICAL definition not found")
    os_h += (
        "\n/* sssv-nx N04: keep the full host pointer and intern it as a 32-bit token. */\n"
        "#include \"sssvnx_gfx_token.h\"\n"
        "#undef OS_K0_TO_PHYSICAL\n"
        "#define OS_K0_TO_PHYSICAL(x) ((u32)sssvnx_gfx_token_from_ptr((const void *)(x)))\n"
        "#undef OS_PHYSICAL_TO_K0\n"
        "#define OS_PHYSICAL_TO_K0(x) ((void *)(uintptr_t)(x))\n"
    )
    with open(os_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(os_h)

    # The shared loader now takes destination capacities; stage its prototype
    # so every game caller compiles against the bounded signature.
    functions_path = os.path.join(stage, "include", "functions.h")
    with open(functions_path, encoding="utf-8") as handle:
        functions_h = handle.read()
    functions_h = replace_once(
        functions_h,
        "s16  load_level_text_data(s16 language, s16 level, u16 *msg_lengths, s16 *dst);",
        "s16  load_level_text_data(s16 language, s16 level, u16 *msg_offsets, s16 *dst, s16 msg_offsets_count, s16 data_capacity);",
        "functions.h load_level_text_data capacity declaration")
    functions_h = replace_once(
        functions_h,
        "// overlay2_72C680\n"
        "u32  get_uncompressed_size(u8 *arg0);\n"
        "s32  get_compressed_size(u8 *arg0);\n"
        "s32  copy_or_extract(u8 *src, u8 *dst, s32 unused);\n"
        "void load_level_data(u8);\n"
        "void load_level_data_sections(void);\n",
        "// overlay2_72C680 (sssv-nx bounded level stream boundary)\n"
        "void load_level_data(s16 level);\n"
        "int  load_level_data_sections(void);\n",
        "functions.h bounded level declarations")
    with open(functions_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(functions_h)

    # --- code files ---------------------------------------------------------
    code_dir = os.path.join(stage, "src.us")
    os.makedirs(os.path.join(code_dir, "core"), exist_ok=True)

    def stage_code(relative, patches):
        src = os.path.join(args.sssv, "src.us", relative)
        ensure(os.path.exists(src), "missing source " + src)
        with open(src, encoding="utf-8", errors="replace") as handle:
            text = handle.read()
        for patch in patches:
            if len(patch) == 3:
                old, new, label = patch
                ensure(old in text, "expected text not found in %s: %s" % (relative, label))
                text = text.replace(old, new)
            else:
                signature, old, new, label = patch
                text = replace_once_in_function(text, signature, old, new,
                                                "%s: %s" % (relative, label))
        dst = os.path.join(code_dir, relative)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        return dst

    def patch_staged_text(relative, transform):
        dst = os.path.join(code_dir, relative)
        with open(dst, encoding="utf-8", errors="replace") as handle:
            before = handle.read()
        after = transform(before)
        ensure(after != before, "staged transform made no change: " + relative)
        with open(dst, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(after)
        return dst

    def stage_transformed(relative, transform):
        stage_code(relative, [])
        return patch_staged_text(relative, transform)

    stage_code("main_C770.c", [
        ("#include <ultra64.h>\n", "#include <ultra64.h>\n#include <stdint.h>\n\n"
         "extern void sssv_native_gfx_mark_failure(const char *reason);\n", "stdint"),
        (
            "void submit_graphics_task(FrameContext *fc, s32 data_ptr, s32 data_size, s8 type, s32 msg, s32 flags) {\n"
            "    struct OSScTask_s *task;\n"
            "\n"
            "    gMainDL = fc->dl.mainDL;\n"
            "    // FIXME: use correct struct instead of struct031\n"
            "    task = (struct OSScTask_s *)&fc->tasks[taskIdx];\n",
            "void submit_graphics_task(FrameContext *fc, uintptr_t data_ptr, s32 data_size, s8 type, void *msg, s32 flags) {\n"
            "    struct OSScTask_s *task;\n"
            "\n"
            "    if (taskIdx >= 12 || data_size <= 0 || (data_size & 7) != 0) {\n"
            "        sssv_native_gfx_mark_failure(\"submit-task-invalid\");\n"
            "        return;\n"
            "    }\n"
            "\n"
            "    gMainDL = fc->dl.mainDL;\n"
            "    task = (struct OSScTask_s *)&fc->tasks[taskIdx];\n",
            "full-width task submission",
        ),
        (
            "    task->msg = (OSMesg) msg; /* always 2 */",
            "    task->msg = (OSMesg) msg; /* full-width completion pointer */",
            "completion pointer",
        ),
        (
            "    osSendMesg(osScGetCmdQ(&sc), task, 1);\n"
            "    taskIdx++;",
            "    if (osSendMesg(osScGetCmdQ(&sc), task, OS_MESG_NOBLOCK) != 0) {\n"
            "        sssv_native_gfx_mark_failure(\"submit-queue-full\");\n"
            "        return;\n"
            "    }\n"
            "    taskIdx++;",
            "submit queue result",
        ),
    ])

    stage_code("overlay2_78E970.c", [
        (
            "s32 D_803B5764_7C6E14[1] = {D_803B5750_7C6E00};",
            "/* N04: the original 32-bit N64 address-token table. The symbol name\n"
            "   D_803B5750_7C6E00 encodes the exact token; &symbol is not a constant\n"
            "   on a 64-bit PIE and is not the original N64 operand either. Keep the\n"
            "   original s32 declaration and the exact token bit pattern. */\n"
            "s32 D_803B5764_7C6E14[1] = { (s32)0x803B5750u };",
            "address-token table",
        ),
    ])

    stage_code("overlay1_6384F0.c", [
        (
            "#include \"common.h\"\n",
            "#include \"common.h\"\n#include \"sssvnx_address_model.h\"\n",
            "address-model include",
        ),
        (
            "func_8013328C(0x2C23, 0x9F, 0x40, 1.0f, (D_8029A014_63D6B4 * 100) + 0x1000, 0);",
            "func_8013328C((void *)SSSVNX_SOUND_LITERAL(0x2C23), 0x9F, 0x40, 1.0f, (D_8029A014_63D6B4 * 100) + 0x1000, 0);",
            "sound literal identity",
        ),
        (
            "void func_802950B8_638758(void) {\n"
            "    s16 *src;\n"
            "    s16 *dst;\n"
            "\n"
            "    font_init();\n",
            "void func_802950B8_638758(void) {\n"
            "    s16 *src;\n"
            "    s16 *dst;\n"
            "\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE title_init font_enter\\n\");\n"
            "    font_init();\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE title_init font_done\\n\");\n",
            "title init font markers",
        ),
        (
            "    UnpackRNC((RNC_fileptr)img_menu_trademark_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x74050);\n"
            "\n"
            "    // load \"lang34.dat\"\n"
            "    load_level_text_data(gEepromGlobal.language, 33, D_8022E3F0.messages, D_8022E3F0.data);\n"
            "\n"
            "    src = get_message_address_by_id(MSG_CONTROLLER_NOT_CONNECTED);\n"
            "    dst = gNoControllerMessageText;\n"
            "    COPY_MESSAGE(src, dst);\n"
            "\n"
            "    src = get_message_address_by_id(MSG_PRESS_START);\n"
            "    dst = D_80204368;\n"
            "    COPY_MESSAGE(src, dst);\n"
            "}\n",
            "    UnpackRNC((RNC_fileptr)img_menu_trademark_rgba16_rnc_rgba16__rnc, D_80302E88 + 0x74050);\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE title_init images_done\\n\");\n"
            "\n"
            "    // load \"lang34.dat\"\n"
            "    load_level_text_data(gEepromGlobal.language, 33, D_8022E3F0.messages, D_8022E3F0.data);\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE title_init lang_done\\n\");\n"
            "\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE title_init copy_enter\\n\");\n"
            "    src = get_message_address_by_id(MSG_CONTROLLER_NOT_CONNECTED);\n"
            "    dst = gNoControllerMessageText;\n"
            "    COPY_MESSAGE(src, dst);\n"
            "\n"
            "    src = get_message_address_by_id(MSG_PRESS_START);\n"
            "    dst = D_80204368;\n"
            "    COPY_MESSAGE(src, dst);\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE title_init done\\n\");\n"
            "}\n",
            "title init stage markers",
        ),
        (
            "    if (D_80299FEC_63D68C == 0) {\n"
            "        func_802950B8_638758(); // decompress newscaster video\n"
            "        D_80299FEC_63D68C = 1;\n",
            "    if (D_80299FEC_63D68C == 0) {\n"
            "        osSyncPrintf(\"SSSV_NATIVE_TRACE title_init enter\\n\");\n"
            "        func_802950B8_638758(); // decompress newscaster video\n"
            "        osSyncPrintf(\"SSSV_NATIVE_TRACE title_init return\\n\");\n"
            "        D_80299FEC_63D68C = 1;\n",
            "title init enter marker",
        ),
        (
            "void render_intro_overlay_frame_63BF88(void) {\n"
            "    gScreenWidth = 320;\n",
            "void render_intro_overlay_frame_63BF88(void) {\n"
            "    static u8 sssvTraceStage = 0;\n"
            "    if (sssvTraceStage == 0) {\n"
            "        sssvTraceStage = 1;\n"
            "        osSyncPrintf(\"SSSV_NATIVE_TRACE overlay1_frame enter\\n\");\n"
            "    }\n"
            "    gScreenWidth = 320;\n",
            "overlay1 frame enter marker",
        ),
        (
            "    render_title_screen_frame(&gFrameContext[D_80152EB8]);\n"
            "    if (gIntroTransitionPending != 0) {\n",
            "    if (sssvTraceStage == 1) {\n"
            "        sssvTraceStage = 2;\n"
            "        osSyncPrintf(\"SSSV_NATIVE_TRACE overlay1_frame pre_title\\n\");\n"
            "    }\n"
            "    render_title_screen_frame(&gFrameContext[D_80152EB8]);\n"
            "    if (sssvTraceStage == 2) {\n"
            "        sssvTraceStage = 3;\n"
            "        osSyncPrintf(\"SSSV_NATIVE_TRACE overlay1_frame done\\n\");\n"
            "    }\n"
            "    if (gIntroTransitionPending != 0) {\n",
            "overlay1 frame title markers",
        ),
    ])
    patch_staged_text(
        "overlay1_6384F0.c",
        lambda text: transform_text_callers("src.us/overlay1_6384F0.c", text))
    patch_staged_text("overlay1_6384F0.c", transform_scene_observe_overlay1)
    patch_staged_text("overlay1_6384F0.c", transform_mods_intro_input)
    patch_staged_text("overlay1_6384F0.c", transform_intro_trademark_fade)
    patch_staged_text("overlay1_6384F0.c",
                      transform_intro_news_image_cache_invalidation)
    stage_transformed("overlay1_63C310.c",
                      transform_framebuffer_consumer_overlay1_63C310)

    stage_code("core/audiomgr.c", [
        (
            "#include \"simple.h\"\n",
            "#include \"simple.h\"\n#include \"sssvnx_address_model.h\"\n",
            "address-model include",
        ),
        (
            "Sound *get_sound_by_object_and_id(s32 arg0, s16 id) {",
            "Sound *get_sound_by_object_and_id(uintptr_t arg0, s16 id) {",
            "sound lookup width",
        ),
        (
            "snd = get_sound_by_object_and_id(object, id);",
            "snd = get_sound_by_object_and_id((uintptr_t)object, id);",
            "sound lookup call",
        ),
        (
            "newSnd.object = object;",
            "newSnd.object = (uintptr_t)object;",
            "sound identity store",
        ),
        (
            "snd->sndID, snd->object, snd->counter",
            "snd->sndID, (void *)snd->object, snd->counter",
            "sound identity log",
        ),
    ])
    if args.native_audio:
        patch_staged_text("core/audiomgr.c", transform_audio_native_audiomgr)

    # Overlay code is linked into the native image. The original DMA copy puts
    # it in a code buffer that the native link does not use; keep the call and
    # its ordering, drop only the copy.
    stage_code("main_7770.c", [
        (
            "#include <ultra64.h>\n",
            "#include <ultra64.h>\n\n"
            "extern void sssv_native_overlay_load(u8 overlay_id);\n",
            "overlay load declaration",
        ),
        (
            "void load_overlay(u8 id) {\n    s32 pad UNUSED;\n\n    stop_all_sounds();",
            "void load_overlay(u8 id) {\n    (void)id;\n    sssv_native_overlay_load(id);\n    stop_all_sounds();\n\n#if 0\n    /* Native route: overlay code is linked at its final host address. */",
            "overlay stub open",
        ),
        (
            "#ifdef __sgi\n    if ((!pad) && (!pad)) {};\n#endif\n}",
            "#endif\n    osSyncPrintf(\"SSSV_NATIVE overlay=%u linked=native\\n\", id);\n}",
            "overlay stub close",
        ),
    ])

    # devkitA64 GCC 16.1.0 miscompiles the u16-indexed strcpy loop in
    # core/string.c (the x2 byte index never advances, so destinations become
    # empty). Stage a pointer-loop implementation with the same IDO signature
    # and NUL-termination semantics. The helper is renamed to sssvnx_game_strcpy
    # by the build and is currently GC-discarded; fixing the source prevents a
    # latent broken function if a game object ever references it.
    stage_code("core/string.c", [
        (
            "void strcpy(u8* dst, u8 *src) {\n"
            "    u16 i = 0;\n"
            "    while (src[i] != 0) {\n"
            "        dst[i] = src[i];\n"
            "        i++;\n"
            "    }\n"
            "    dst[i] = '\\0'; // NUL terminate\n"
            "}\n",
            "void strcpy(u8* dst, u8 *src) {\n"
            "    u8 *d = dst;\n"
            "    u8 *s = src;\n"
            "    while (*s != 0) {\n"
            "        *d++ = *s++;\n"
            "    }\n"
            "    *d = '\\0'; // NUL terminate\n"
            "}\n",
            "strcpy codegen workaround",
        ),
    ])

    # The first Overlay-2 frame loads img_water with a 0x2200-byte DMA. The
    # pinned decomp declares gWaterTextureBuffer as only 2000 bytes; on the
    # native link layout the overflow hits D_800BA760.
    stage_transformed("buffers/images.c", transform_images_buffers)
    stage_transformed("buffers/gfxspecific.c", transform_gfxspecific_buffer)

    # Bounded serialized level-data boundary and RNC hardening.
    stage_transformed("core/rnc.c", transform_rnc_bounded)
    stage_transformed("overlay2_72C680.c", transform_level_loader)

    # Segment buffers: the native link owns real arrays; the decomp's linker
    # symbols are not defined by the libnx link script.
    stage_code("sssv/init.c", [
        (
            "#include \"common.h\"\n",
            "#include \"common.h\"\n\nextern u8 gfxdlist[320000];\n",
            "buffer extern",
        ),
        (
            "SSSV_ASSERT(len < (_gfxdlistSegmentEnd - _gfxdlistSegmentStart), \"../src/init.c\", 93);\n    gSegment1Base = _gfxdlistSegmentStart;",
            "SSSV_ASSERT(len <= sizeof(gfxdlist), \"../src/init.c\", 93);\n    gSegment1Base = gfxdlist;",
            "segment1 buffer",
        ),
        (
            "SSSV_ASSERT(len <= sizeof(WaterTexture), \"../src/init.c\", 115);",
            "SSSV_ASSERT(len <= sizeof(gWaterTextureBuffer), \"../src/init.c\", 115);",
            "water texture destination capacity",
        ),
    ])

    stage_code("sssv/animinit.c", [
        (
            "#include \"common.h\"\n",
            "#include \"common.h\"\n\nextern u8 gfxanim[95520];\nextern u8 gfxspecific[0x9C40];\n",
            "buffer externs",
        ),
        (
            "_gfxanimSegmentEnd - _gfxanimSegmentStart",
            "(gfxanim + sizeof(gfxanim)) - gfxanim",
            "gfxanim size",
        ),
        (
            "_gfxspecificSegmentEnd - _gfxspecificSegmentStart",
            "(gfxspecific + sizeof(gfxspecific)) - gfxspecific",
            "gfxspecific size",
        ),
        ("_gfxanimSegmentStart", "gfxanim", "gfxanim start"),
        ("_gfxspecificSegmentStart", "gfxspecific", "gfxspecific start"),
    ])

    stage_code("core/fontinit.c", [
        (
            "#include \"common.h\"\n",
            "#include \"common.h\"\n\nextern u8 fontbuffer[57008];\n",
            "fontbuffer extern",
        ),
        (
            "_fontbufferSegmentEnd - _fontbufferSegmentStart",
            "(fontbuffer + sizeof(fontbuffer)) - fontbuffer",
            "fontbuffer size",
        ),
        ("_fontbufferSegmentStart", "fontbuffer", "fontbuffer start"),
        (
            "    gFontSegmentBase = (s16*)D_8022E3F0.scratch;\n"
            "    dma_read(_fontsSegmentRomStart, (void*)D_8022E3F0.scratch, len);\n"
            "    UnpackRNC((RNC_fileptr)D_8022E3F0.scratch, fontbuffer);\n",
            "    gFontSegmentBase = (s16*)D_8022E3F0.scratch;\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE font_init dma_enter\\n\");\n"
            "    dma_read(_fontsSegmentRomStart, (void*)D_8022E3F0.scratch, len);\n"
            "    osSyncPrintf(\"SSSV_NATIVE_TRACE font_init dma_done\\n\");\n"
            "    {\n"
            "        WORD font_rnc_rc = UnpackRNC((RNC_fileptr)D_8022E3F0.scratch, fontbuffer);\n"
            "        osSyncPrintf(\"SSSV_NATIVE_TRACE font_init rnc_rc=%d\\n\", (int)font_rnc_rc);\n"
            "    }\n",
            "font init stage markers",
        ),
    ])

    stage_transformed("main_78F0.c", transform_text_loader)

    # The production compat header rewrites gSPSprite2DBase(pkt, s) to stage
    # sssvnx_sprite_stage(s) and encode the stable copy token in w1. The
    # descriptor is a full-width host pointer, so both draw_sprite callers must
    # pass the live pointer directly. Wrapping it in OS_K0_TO_PHYSICAL turns it
    # into a 32-bit token first; the snapshot helper would then memcpy from that
    # token value. Remove only these two outer wrappers and require exactly one
    # match inside each named function so source drift fails staging.
    sprite_base_old = ("gSPSprite2DBase((*dl)++, "
                       "OS_K0_TO_PHYSICAL(&gDisplayListContext->sprites["
                       "gDisplayListContext->usedSprites]));")
    sprite_base_new = ("gSPSprite2DBase((*dl)++, "
                       "&gDisplayListContext->sprites[gDisplayListContext->usedSprites]);")
    stage_code("main_10DC0.c", [
        (
            "void draw_sprite_with_prim_depth(Gfx **dl, uSprite *arg1, u16 width, "
            "u16 height, u16 scale_x, u16 scale_y, u8 flip_x, u8 flip_y, "
            "u16 p_screen_x, u16 p_screen_y, u16 z) {",
            sprite_base_old,
            sprite_base_new,
            "prim-depth Sprite2D BASE live descriptor",
        ),
        (
            "void draw_sprite(Gfx **dl, uSprite *sprite, u16 width, u16 height, "
            "u16 scale_x, u16 scale_y, u8 flip_x, u8 flip_y, u16 p_screen_x, "
            "u16 p_screen_y, u8 depth) {",
            sprite_base_old,
            sprite_base_new,
            "Sprite2D BASE live descriptor",
        ),
    ])
    main_10dc0_path = os.path.join(code_dir, "main_10DC0.c")
    with open(main_10dc0_path, encoding="utf-8", errors="replace") as handle:
        main_10dc0 = handle.read()
    ensure("OS_K0_TO_PHYSICAL" not in main_10dc0,
           "main_10DC0.c still contains OS_K0_TO_PHYSICAL after staging")
    ensure(main_10dc0.count("gSPSprite2DBase(") == 2,
           "main_10DC0.c must contain exactly two gSPSprite2DBase calls")

    # R47/R49: bound every text caller by its destination and cover the two
    # remaining overlay-2/UI Sprite2D BASE wrappers (coordinates untouched).
    stage_transformed(
        "overlay1_63C660.c",
        lambda text: transform_text_callers("src.us/overlay1_63C660.c", text))
    stage_transformed(
        "overlay2_7A0DA0.c",
        lambda text: transform_overlay2_base(
            "overlay2_7A0DA0.c",
            transform_text_callers("src.us/overlay2_7A0DA0.c", text)))
    stage_transformed(
        "sssv/ui_main_menu.c",
        lambda text: transform_overlay2_base(
            "sssv/ui_main_menu.c",
            transform_text_callers("src.us/sssv/ui_main_menu.c", text)))

    # core/dma.c receives a completion into a four-byte s32. On the N64 the
    # message word is 32 bits so that is exact; on AArch64 an OSMesg is 8
    # bytes and osRecvMesg would write past the slot. Use the SDK's own type
    # and verify the copied header after the 0x20 read.
    stage_code("core/dma.c", [
        (
            "void read_rom_header(void) {\n    dma_read((void*)32, &D_80204240, 32);\n}",
            "extern int sssv_native_rom_header_check(const void *bytes);\n\n"
            "void read_rom_header(void) {\n"
            "    dma_read((void*)32, &D_80204240, 32);\n"
            "    /* Verify offset 0x20, the copied bytes and the country code. */\n"
            "    (void)sssv_native_rom_header_check(&D_80204240);\n"
            "}",
            "header verification",
        ),
        (
            "void dma_read(u8 *devAddr, void *vAddr, s32 nbytes) {\n    s32 mesg;",
            "void dma_read(u8 *devAddr, void *vAddr, s32 nbytes) {\n    OSMesg mesg;",
            "receive slot width",
        ),
        (
            "osRecvMesg(&D_8028D078, (OSMesg)&mesg, OS_MESG_BLOCK);",
            "osRecvMesg(&D_8028D078, &mesg, OS_MESG_BLOCK);",
            "receive call",
        ),
    ])

    # Default mode keeps N07 deferred: skipping initialise_audio leaves
    # gAudioInitialized == 0, so every game-facing audio entry point guards on
    # it (src.us/core/audiomgr.c) and the AL layer stays inert. With
    # --native-audio the original call is retained and runs on the clean-room
    # native 2.0I AL runtime (SSSVNX_NATIVE_AUDIO=ON, opt-in).
    stage_code("core/thread6.c", [
        (
            "#include <ultra64.h>\n",
            "#include <ultra64.h>\n"
            "\n"
            "/* Shared, host-tested scheduler accounting and overlay dispatch. */\n"
            "extern u16 sssv_sched_counter_submit(u16 counter);\n"
            "extern u16 sssv_sched_counter_done(u16 counter);\n"
            "extern void sssv_native_transition_drain(OSMesgQueue *queue, OSMesg *message, u16 *counter);\n"
            "extern void sssv_native_overlay_frame(s8 overlay_id);\n",
            "native scheduler declarations",
        ),
        (
            "    initialise_audio((s32 *)&D_80286328);",
            audio_initialise_statement(args.native_audio),
            "audio initialisation",
        ),
        (
            "                D_80152EBC += 1;",
            "                D_80152EBC = sssv_sched_counter_submit(D_80152EBC);",
            "submit counter",
        ),
        (
            "            D_80152EBC -= 1;",
            "            D_80152EBC = sssv_sched_counter_done(D_80152EBC);",
            "done counter",
        ),
        (
            "        if (D_80152E9C == 0) {\n"
            "            func_80294E50_6384F0(); // call overlay1 entrypoint\n"
            "        } else {",
            "        if (D_80152E9C == 0) {\n"
            "            /* Overlay 1 is the menu/attract overlay; overlay 2 owns the\n"
            "               gameplay entry. Dispatch by the selected overlay, not by\n"
            "               the decompiler's overlay1 symbol name. */\n"
            "            sssv_native_overlay_frame(D_80152E90);\n"
            "        } else {",
            "overlay dispatch",
        ),
        (
            "void func_8012A400(void) {\n"
            "    s16 i;\n"
            "\n"
            "    for (i = 0; i < 4; i++) {\n"
            "        osRecvMesg(&D_8028D060, (OSMesg *)&D_80204298, OS_MESG_BLOCK);\n"
            "        if (D_80204298->type == 2) {\n"
            "            i = 100; // thats more than 4!\n"
            "        }\n"
            "    }\n"
            "\n"
            "    D_80152EBC = 0;\n"
            "}",
            "void func_8012A400(void) {\n"
            "    /* The original loop consumed up to four messages and then cleared\n"
            "       D_80152EBC unconditionally, discarding a frame still in flight.\n"
            "       The shared drain subtracts only the done messages it actually\n"
            "       consumed. See sched_core.c and sched_core_test.cpp. */\n"
            "    sssv_native_transition_drain(&D_8028D060, (OSMesg *)&D_80204298, &D_80152EBC);\n"
            "}",
            "transition drain",
        ),
    ])
    patch_staged_text("core/thread6.c", transform_thread6_production_scene)
    patch_staged_text("core/thread6.c", transform_framebuffer_consumer_thread6)

    # objects.c converts a level-segment collision token in place. The original
    # test/cast narrows a host pointer to s32, which truncates on LP64 and makes
    # a second load misclassify an already-converted pointer.
    stage_code("sssv/objects.c", [
        (
            "#include <ultra64.h>\n",
            "#include <ultra64.h>\n#include <stdint.h>\n",
            "stdint",
        ),
        (
            "        if ((obj->collision != NULL) && (((s32)obj->collision & 0xF0000000) == 0)) {\n"
            "            obj->collision = gSegment1Base + SEGMENT_OFFSET((s32)obj->collision);\n"
            "        }",
            "        if ((obj->collision != NULL) &&\n"
            "            ((((uintptr_t)obj->collision) & 0xF0000000u) == 0)) {\n"
            "            obj->collision = (Collision *)(gSegment1Base +\n"
            "                SEGMENT_OFFSET((uintptr_t)obj->collision));\n"
            "        }",
            "collision token width",
        ),
    ])

    # N64 KSEG physical-address masks (`& 0x1FFFFFFF`) strip the high bits
    # of a native host pointer. Localize the overlay-2 stall to
    # the masked LookAt operand emitted by sssv/hilites.c; stage that fix and
    # the two other same-class masked pointer sites so every generated-list
    # operand passes the full host pointer to the compat token macros.
    stage_transformed("sssv/hilites.c", transform_hilites_kseg_pointers)
    stage_transformed("sssv/teleporters.c", transform_teleporters_kseg_pointers)
    stage_transformed("sssv/animals/tortoise.c", transform_tortoise_kseg_pointers)
    # overlay2_6AE5A0.c render_dynamic_texture_billboards hard-codes a KSEG0
    # +0x80000000 bias on the LP64 host image symbol instead of the staged
    # OS_PHYSICAL_TO_K0 identity macro used by its neighbors. The bogus
    # pointer caused a G_SETIMG stall.
    stage_transformed("overlay2_6AE5A0.c", transform_overlay2_6ae5a0_kseg_pointers)
    stage_transformed("sssv/collision.c",
                      transform_collision_deleted_entity_guard)
    stage_transformed("sssv/visibility.c",
                      transform_visibility_detail_distance)
    patch_staged_text("sssv/visibility.c", transform_widescreen_visibility)
    # The sheep wool morph mutates raw big-endian gfxanim
    # target vertices in place. Keep the target big-endian on disk and let the
    # existing G_VTX translator perform the single host conversion.
    stage_transformed("sssv/animals/sheep.c", transform_sheep_morph_big_endian)
    # sheep.c includes the unchanged sibling header by quoted name; put it
    # next to the staged source (same as tortoise.h below).
    sheep_header_src = os.path.join(
        args.sssv, "src.us", "sssv", "animals", "sheep.h")
    ensure(os.path.isfile(sheep_header_src),
           "missing source " + sheep_header_src)
    sheep_header_dst = os.path.join(
        code_dir, "sssv", "animals", "sheep.h")
    os.makedirs(os.path.dirname(sheep_header_dst), exist_ok=True)
    shutil.copyfile(sheep_header_src, sheep_header_dst)
    # tortoise.c includes the unchanged sibling header by quoted name. Its
    # pinned directory is not on the game include path, so put the header next
    # to its staged source.
    tortoise_header_src = os.path.join(
        args.sssv, "src.us", "sssv", "animals", "tortoise.h")
    ensure(os.path.exists(tortoise_header_src),
           "missing source " + tortoise_header_src)
    tortoise_header_dst = os.path.join(
        code_dir, "sssv", "animals", "tortoise.h")
    os.makedirs(os.path.dirname(tortoise_header_dst), exist_ok=True)
    shutil.copyfile(tortoise_header_src, tortoise_header_dst)

    # --- generated data -----------------------------------------------------
    symbols = {}
    with open(os.path.join(args.sssv, "symbol_addrs.us.txt"), encoding="utf-8", errors="replace") as handle:
        for line in handle:
            match = re.match(r"\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+)", line)
            if match:
                symbols[match.group(1)] = int(match.group(2), 16)
    assets = asset_symbols_from_yaml(os.path.join(args.sssv, "sssv.us.yaml"))

    # The pinned dan.h declares the 33 rigs as arrays while the two C data
    # controls define scalar flexible-array RigAnimation objects. Stage both
    # dan.c and a declaration-compatible dan.h so quoted includes see the fix.
    # S47-V02: balance render_rig_instance_xlu's MODELVIEW stack so later
    # translucent objects and the geometry-only world-cell passes inherit the
    # caller's modelview depth instead of a leaked rig transform.
    stage_transformed("sssv/dan.c", transform_dan_rig_modelview_balance)
    dan_header_src = os.path.join(args.sssv, "src.us", "sssv", "dan.h")
    ensure(os.path.exists(dan_header_src), "missing source " + dan_header_src)
    with open(dan_header_src, encoding="utf-8", errors="replace") as handle:
        dan_header = transform_dan_header(handle.read())
    dan_header_dst = os.path.join(code_dir, "sssv", "dan.h")
    os.makedirs(os.path.dirname(dan_header_dst), exist_ok=True)
    with open(dan_header_dst, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(dan_header)

    data_src = os.path.join(args.sssv, "src.us", "data")
    data_dst = os.path.join(code_dir, "data")
    os.makedirs(data_dst, exist_ok=True)
    report = {"files": 0, "replacements": 0, "non_identifier": [], "unresolved": [], "tokens": {}, "static": []}
    # overlay1 also owns static Gfx arrays (gIntroRevealQuadDl, D_80299F38_...).
    # Their address operands are host-pointer symbols in a static initializer,
    # so they get the same token transform as the generated data segments.
    overlay1_path = os.path.join(code_dir, "overlay1_6384F0.c")
    with open(overlay1_path, encoding="utf-8", errors="replace") as handle:
        overlay1 = handle.read()
    overlay1 = transform_data_file(overlay1, symbols, assets, report)
    with open(overlay1_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write(overlay1)

    data_files = sorted(f for f in os.listdir(data_src) if f.endswith(".c"))
    for name in data_files:
        src_path = os.path.join(data_src, name)
        with open(src_path, encoding="utf-8", errors="replace") as handle:
            text = handle.read()
        text = transform_data_file(text, symbols, assets, report)
        with open(os.path.join(data_dst, name), "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        report["files"] += 1

    ensure(not report["unresolved"],
           "unresolved address symbols: %s" % report["unresolved"][:10])
    ensure(not report["non_identifier"],
           "non-identifier address operands: %s" % report["non_identifier"][:10])

    # Absolute 0x80xxxxxx operands point at linked host objects, not at a
    # segment bank. Emit the range table so the runtime registry can resolve
    # them without assuming a VRAM mapping.
    static_pairs = {}
    for symbol, token in report["static"]:
        static_pairs[token] = symbol
    ordered = sorted(static_pairs.items())
    # SEGMENT_OFFSET() operands that are host symbols: the original 24-bit
    # offset is recovered from symbol_addrs or from the `D_XXXXXXXX_...` name.
    segment_symbols = set()
    segment_pattern = re.compile(r"SEGMENT_OFFSET\s*\(\s*([A-Za-z_]\w*)")
    for base, _, files in os.walk(os.path.join(args.sssv, "src.us")):
        for name in files:
            if not name.endswith(".c"):
                continue
            with open(os.path.join(base, name), encoding="utf-8", errors="replace") as handle:
                for ident in segment_pattern.findall(handle.read()):
                    if ident.startswith("img_"):
                        continue
                    if ident in symbols:
                        segment_symbols.add((ident, symbols[ident]))
                    else:
                        match = re.match(r"D_([0-9A-Fa-f]{8})_", ident)
                        if match:
                            segment_symbols.add((ident, int(match.group(1), 16)))
    static_lines = [
        "/* Generated by stage_game_sources.py. Do not edit. */",
        "#include \"sssvnx_gfx_token.h\"",
        "",
    ]
    for token, symbol in ordered:
        static_lines.append("extern unsigned char %s[];" % symbol)
    for ident, _ in sorted(segment_symbols):
        static_lines.append("extern unsigned char %s[];" % ident)
    static_lines.append("")
    static_lines.append("void sssvnx_register_static_symbols(void) {")
    for index, (token, symbol) in enumerate(ordered):
        if index + 1 < len(ordered):
            span = max(1, min(ordered[index + 1][0] - token, 0x10000))
        else:
            span = 0x1000
        static_lines.append(
            "    sssvnx_gfx_register_static(0x%08Xu, %s, 0x%Xu);" % (token, symbol, span)
        )
    for ident, vram in sorted(segment_symbols):
        static_lines.append(
            "    sssvnx_gfx_register_symbol_host((uintptr_t)%s, 0x%08Xu);" % (ident, vram)
        )
    static_lines.append("}")
    static_lines.append("")
    static_dir = os.path.join(stage, "src")
    os.makedirs(static_dir, exist_ok=True)
    with open(os.path.join(static_dir, "sssvnx_static_tokens.c"),
              "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(static_lines))

    # Comic Sans glyph advance widths (D_80154370): pinned asm/data/2FA70.data.s
    # carries the 400-byte ROM table. The old libultra_native_extra.c stub was a
    # zero-filled placeholder that collapsed centered text (PRESS START) into
    # one overlapping glyph; stage the verified table into the build instead.
    glyph_gen = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                             "gen_glyph_widths.py")
    glyph_asm = os.path.join(args.sssv, "asm", "data", "2FA70.data.s")
    ensure(os.path.isfile(glyph_asm),
           "missing pinned glyph-width asm source: " + glyph_asm)
    glyph_out = os.path.join(static_dir, "sssvnx_glyph_widths.c")
    proc = subprocess.run(
        [sys.executable, glyph_gen, "--asm", glyph_asm, "--out", glyph_out],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    ensure(proc.returncode == 0,
           "glyph-width generation failed: " + proc.stderr.strip())
    if proc.stdout.strip():
        print(proc.stdout.strip())

    standalone_files = []
    overlay2_code_files = []
    if args.overlay2_linked:
        stage_transformed("overlay2_6A6500.c", transform_scene_observe_overlay2)
        patch_staged_text("overlay2_6A6500.c", transform_widescreen_overlay2)
        patch_staged_text("overlay2_6A6500.c",
                          transform_framebuffer_consumer_overlay2)
        patch_staged_text("overlay2_6A6500.c",
                          transform_world_cell_state_barrier)
        overlay2_code_files.append("src.us/overlay2_6A6500.c")
        stage_transformed("sssv/starfield.c", transform_starfield_observe)
        patch_staged_text("sssv/starfield.c", transform_widescreen_starfield)
        overlay2_code_files.append("src.us/sssv/starfield.c")
        stage_transformed("sssv/billboards.c", transform_widescreen_billboards)
        overlay2_code_files.append("src.us/sssv/billboards.c")
        if args.diagnostic:
            patch_staged_text("overlay2_6A6500.c", transform_overlay2_frame_diag)
    if args.diagnostic and args.overlay2_linked:
        patch_staged_text("core/thread6.c", transform_thread6_diag)
    if args.overlay2_linked:
        # ON-only declaration/alias fixes for the residual non-animal overlay-2
        # data. Animal/pose data moved to C headers in mkst/sssv PR #170; OFF
        # builds never stage these files. The group gates keep incremental
        # batch relinks faithful until the owning batch is selected; the
        # production default is all groups.
        transforms = []
        if "independent" in overlay2_groups:
            transforms.append(("overlay2_707310.c",
                               transform_707310_d52e8_tail))
        if "particles" in overlay2_groups:
            transforms.append(("overlay2_6DCA10.c",
                               transform_6dca10_particle_alias))
        for rel, transform in transforms:
            stage_transformed(rel, transform)
            overlay2_code_files.append("src.us/" + rel)

        # Overlay-2 standalone terminal state interval carried only as pinned
        # asm source. Generate typed writable definitions into the stage (never
        # the pin). PR #170 moved 7C6F90 into behaviours.c.
        gen_script = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                  "gen_standalone_data.py")
        asm_path = os.path.join(args.sssv, "asm", "data", "7C79C0.data.s")
        ensure(os.path.isfile(asm_path),
               "missing pinned overlay-2 standalone data source: " + asm_path)
        out_name = "sssvnx_terminal_data_7C79C0.c"
        out_path = os.path.join(static_dir, out_name)
        proc = subprocess.run(
            [sys.executable, gen_script, "--asm", asm_path, "--out", out_path],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        ensure(proc.returncode == 0,
               "standalone data generation failed (7C79C0): %s" %
               proc.stderr.strip())
        if proc.stdout.strip():
            print(proc.stdout.strip())
        standalone_files.append("src/" + out_name)

    if args.diagnostic and args.overlay2_linked:
        # Deep diagnostic-only overlays for the frame-562 investigation. The
        # files with existing production transforms are patched in place after
        # those transforms; the remaining files get a diagnostic staged copy.
        # Every transform uses exact anchors and fails closed on drift. The
        # diagnostic helper header is copied only into diagnostic staging so
        # production staging contains no diagnostic-only files.
        diag_header = os.path.join(args.repo, "switch", "native", "compat",
                                   "sssvnx_guest_diag.h")
        ensure(os.path.exists(diag_header),
               "missing project header " + diag_header)
        shutil.copyfile(diag_header,
                        os.path.join(stage, "include", "sssvnx_guest_diag.h"))
        for rel, transform in (
            ("overlay2_725D10.c", transform_overlay2_script_diag),
            ("overlay2_6D9AF0.c", transform_animal_update_diag),
            ("sssv/collist2.c", transform_collist2_diag),
            ("overlay2_7558F0.c", transform_world_build_diag),
            ("overlay2_6AB090.c", transform_world_cell_pass_diag),
        ):
            stage_transformed(rel, transform)
            overlay2_code_files.append("src.us/" + rel)
        # collision.c is already production-staged with the deleted-entity
        # guard; layer the diagnostic markers on that copy instead of
        # replacing it from the pinned tree.
        patch_staged_text("sssv/collision.c", transform_collision_diag)
        overlay2_code_files.append("src.us/sssv/collision.c")
        for rel, transform in (
            ("overlay2_6DCA10.c", transform_particle_diag),
            ("overlay2_707310.c", transform_707310_diag),
        ):
            staged_rel = os.path.join(code_dir, rel)
            ensure(os.path.exists(staged_rel),
                   "diagnostic staging requires the production-staged file " +
                   rel + " (select the matching overlay-2 data group)")
            patch_staged_text(rel, transform)
            overlay2_code_files.append("src.us/" + rel)
        # Diagnostic overlays may patch files already staged by the production
        # overlay-2 transforms; keep the manifest list unique and ordered.
        overlay2_code_files = list(dict.fromkeys(overlay2_code_files))

    manifest = {
        "pin": head,
        "stage": stage,
        "data_files": report["files"],
        "address_replacements": report["replacements"],
        "static_ranges": len(ordered),
        "tokens": report["tokens"],
        "include_files": sum(len(files) for _, _, files in os.walk(os.path.join(stage, "include"))),
        "standalone_data_files": standalone_files,
        "overlay2_groups": overlay2_groups,
        "overlay2_code_files": overlay2_code_files,
        "code_files": list(dict.fromkeys([
            "src.us/main_C770.c",
            "src.us/main_10DC0.c",
            "src.us/overlay2_78E970.c",
            "src.us/overlay1_6384F0.c",
            "src.us/overlay1_63C310.c",
            "src.us/overlay1_63C660.c",
            "src.us/overlay2_7A0DA0.c",
            "src.us/sssv/ui_main_menu.c",
            "src.us/core/audiomgr.c",
            "src.us/main_7770.c",
            "src.us/core/string.c",
            "src.us/sssv/init.c",
            "src.us/sssv/animinit.c",
            "src.us/core/fontinit.c",
            "src.us/main_78F0.c",
            "src.us/core/dma.c",
            "src.us/core/thread6.c",
            "src.us/sssv/objects.c",
            "src.us/sssv/dan.c",
            "src.us/buffers/images.c",
            "src.us/buffers/gfxspecific.c",
            "src.us/core/rnc.c",
            "src.us/overlay2_72C680.c",
            "src.us/sssv/hilites.c",
            "src.us/sssv/teleporters.c",
            "src.us/sssv/animals/tortoise.c",
            "src.us/overlay2_6AE5A0.c",
            "src.us/sssv/collision.c",
            "src.us/sssv/visibility.c",
            "src.us/sssv/animals/sheep.c",
        ] + overlay2_code_files)),
        "dan_header": "src.us/sssv/dan.h",
        "sheep_header": "src.us/sssv/animals/sheep.h",
        "native_audio": bool(args.native_audio),
    }
    with open(os.path.join(stage, "manifest.json"), "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2, sort_keys=True)
        handle.write("\n")

    print("SSSV_NATIVE_STAGE pin=%s data_files=%d replacements=%d include_files=%d"
          % (head, report["files"], report["replacements"], manifest["include_files"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
