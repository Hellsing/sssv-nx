#!/usr/bin/env python3
"""Build and run the real staged Overlay-2 INTRO level-loader host regression.

Stages a fresh pinned source tree, compiles the real production
overlay2_72C680.c level loader, the pinned RNC/string sources and the real
terrain_map consumer with MSVC, and drives load_level_data(36) with the
verified local US 1.0 INTRO data. The test doubles are limited to linker ROM
symbols expressed as the same absolute byte offsets as the target's generated
segment table, and to platform/game-engine boundaries (dma_read, section
consumers). Expected decoded bytes are generated independently at test time
from the verified ROM and pinned SVLE/primary schema; no ROM bytes are committed.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib.util
import io
import json
import os
import contextlib
import re
import shutil
import subprocess
import sys
from pathlib import Path

from pin_reader import sssv_pin
from collections import Counter

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
ROM = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
PIN_COMMIT = sssv_pin(REPO)
ROM_SHA256 = "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473"
ROM_XXH3_64 = "912A068AADB0D0C5"
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")

SLICES = [
    "levels_INTRO",
    "img_levels_europe_rgba16_mipmap",
    "img_levels_europe_ia16_mipmap",
    "img_levels_europe_rgba16_regular",
    "img_levels_THE_ENGINE_ROOM_mipmap",
    "img_levels_THE_ENGINE_ROOM_regular",
    "DMA_INTRO",
    "model_collision_rnc",
]


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def run(args, **kwargs):
    proc = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True, **kwargs)
    if proc.returncode != 0:
        raise SystemExit("command failed (%d): %s\nstdout:\n%s\nstderr:\n%s" %
                         (proc.returncode, " ".join(map(str, args)),
                          proc.stdout, proc.stderr))
    return proc


def parse_segments(path: Path) -> dict[str, int]:
    values = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        m = re.match(r"\s*\.set\s+([A-Za-z0-9_]+),\s*(0x[0-9A-Fa-f]+)", line)
        if m:
            values[m.group(1)] = int(m.group(2), 16)
    return values


def write_shadow_ld_header(src_path: Path, dst_path: Path, values: dict[str, int]) -> None:
    lines = [
        "/* Generated host-test linker-symbol header; not production. */",
        "#ifndef _HEADER_SYMBOLS_H_",
        "#define _HEADER_SYMBOLS_H_",
        "#include <stdint.h>",
    ]
    for line in src_path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"\s*extern\s+Addr\s+([A-Za-z_][A-Za-z0-9_]*)\s*;", line)
        if m:
            name = m.group(1)
            if name in values:
                lines.append("#define %s ((u8 *)(uintptr_t)0x%XULL)" % (name, values[name]))
            else:
                lines.append("extern Addr %s;" % name)
    lines.append("#endif")
    dst_path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def write_rom_slices(out_c: Path, values: dict[str, int], rom: bytes) -> None:
    entries = []
    for name in SLICES:
        sa = "_" + name + "SegmentRomStart"
        sb = "_" + name + "SegmentRomEnd"
        if sa not in values or sb not in values:
            raise SystemExit("missing segment symbols for " + name)
        start, end = values[sa], values[sb]
        if not (0 <= start < end <= len(rom)):
            raise SystemExit("bad slice range for %s" % name)
        entries.append((name, start, end, rom[start:end]))
    lines = [
        "/* Generated at test time from the verified local ROM; not tracked. */",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "typedef struct { uint32_t offset; uint32_t length; const unsigned char *data; } TestRomSlice;",
    ]
    for name, start, end, data in entries:
        lines.append("static const unsigned char slice_%s[%d] = {" % (name, len(data)))
        for i in range(0, len(data), 16):
            lines.append("  " + ",".join("0x%02X" % b for b in data[i:i + 16]) + ",")
        lines.append("};")
    lines.append("const TestRomSlice g_test_rom_slices[] = {")
    for name, start, end, data in entries:
        lines.append("  {0x%Xu, %du, slice_%s}," % (start, len(data), name))
    lines.append("};")
    lines.append("const size_t g_test_rom_slice_count = %d;" % len(entries))
    out_c.write_text("\n".join(lines) + "\n", encoding="ascii")


def fnv1a64(data: bytes) -> int:
    h = 0xCBF29CE484222325
    for b in data:
        h ^= b
        h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def be16(data, off):
    return (data[off] << 8) | data[off + 1]


def be32(data, off):
    return ((data[off] << 24) | (data[off + 1] << 16) |
            (data[off + 2] << 8) | data[off + 3])


def put_le16(buf, off, value):
    buf[off] = value & 0xFF
    buf[off + 1] = (value >> 8) & 0xFF


def swap16_open(buf, off):
    value = (buf[off] << 8) | buf[off + 1]
    put_le16(buf, off, value)


def format_byte_array(name: str, data: bytes) -> list[str]:
    lines = ["static const unsigned char %s[%d] = {" % (name, len(data))]
    for i in range(0, len(data), 20):
        lines.append("  " + ",".join("0x%02X" % b for b in data[i:i + 20]) + ",")
    lines.append("};")
    return lines


COND_TYPES = {0x01, 0x02, 0x03}
REGULAR_TYPES = {0x0F, 0x19, 0x1A, 0x1B, 0x1C, 0x2B, 0x2C, 0x2E, 0x2F,
                 0x31, 0x39, 0x3A, 0x3E, 0x3F, 0x40, 0x42, 0x43, 0x45, 0x46,
                 0x4B, 0x4C, 0x51, 0x54, 0x56, 0x57, 0x58, 0x5B, 0x5C, 0x5E,
                 0x61, 0x62, 0x63}
SIMPLE_TYPES = {0x04, 0x05, 0x06, 0x08, 0x0B, 0x1F, 0x20, 0x21, 0x22, 0x24}
NO_FIELD_TYPES = {0x00, 0x07, 0x09, 0x0A, 0x12, 0x13, 0x28, 0x2D, 0x30, 0x37,
                  0x38, 0x3B, 0x3C, 0x41, 0x49, 0x55, 0x5A, 0x5D}
CUSTOM_COMMAND_SWAPS = {
    0x0C: [4], 0x0D: [0, 2, 4], 0x0E: [0], 0x10: [], 0x11: [2, 4, 6],
    0x14: [0, 2], 0x15: [], 0x16: [], 0x17: [0, 6], 0x18: [0, 6],
    0x1D: [0, 2], 0x1E: [0, 2, 4], 0x23: [0], 0x25: [6], 0x26: [0, 2, 4],
    0x27: [], 0x29: [0], 0x2A: [0], 0x32: [2, 4, 6], 0x33: [0], 0x34: [],
    0x35: [4], 0x36: [0], 0x3D: [0, 2, 4], 0x44: [0, 2], 0x47: [0],
    0x48: [0], 0x4A: [0], 0x4D: [], 0x4E: [], 0x4F: [], 0x50: [],
    0x52: [0, 2], 0x53: [0], 0x59: [], 0x5F: [], 0x60: [2, 4, 6],
    0x64: [], 0x65: [2, 4],
}


def decode_command_record(raw: bytes) -> bytes:
    if len(raw) != 10:
        raise ValueError("command record is not 10 bytes")
    cmd_type = be16(raw, 0)
    out = bytearray(raw)
    put_le16(out, 0, cmd_type)
    payload = raw[2:10]
    if cmd_type in COND_TYPES:
        subtype = payload[0] & 0x3F
        offsets = [6]
        if subtype in (2, 3, 9, 23):
            offsets.append(2)
        if subtype in (17, 18, 19, 20, 21):
            offsets.extend([2, 4])
    elif cmd_type in REGULAR_TYPES:
        offsets = [0, 2, 4, 6]
    elif cmd_type in SIMPLE_TYPES:
        offsets = [0]
    elif cmd_type in NO_FIELD_TYPES:
        offsets = []
    elif cmd_type in CUSTOM_COMMAND_SWAPS:
        offsets = CUSTOM_COMMAND_SWAPS[cmd_type]
    else:
        raise ValueError("unsupported command type 0x%02X" % cmd_type)
    for off in offsets:
        put_le16(out, 2 + off, be16(payload, off))
    return bytes(out)


DAT_DEFINED_FIELDS = [
    (0x00, "unk0", "H"), (0x02, "fogMin", "H"), (0x04, "fogMax", "H"),
    (0x06, "fogRed", "H"), (0x08, "fogGreen", "H"), (0x0A, "fogBlue", "H"),
    (0x0C, "nearClip", "h"), (0x0E, "farClip", "h"),
    (0x10, "waterTileX", "H"), (0x12, "waterTileZ", "H"),
    (0x14, "waterTileWidth", "H"), (0x16, "waterTileDepth", "H"),
    (0x18, "unk18", "H"), (0x1A, "startingAnimalId", "H"),
    (0x1C, "unk1C", "H"), (0x1E, "unk1E", "H"),
    (0x20, "segment", "h"), (0x22, "waterWaveMode", "h"),
    (0x40, "sourceFovY", "h"), (0x42, "primDepthOffset", "h"),
    (0x4C, "waterMode", "h"), (0x4E, "startHeading", "h"),
    (0x50, "cameraHeading", "h"), (0x52, "textureBank", "h"),
]


def generate_expected(sssv: Path, values: dict[str, int], rom: bytes,
                      gfxspecific_bytes: int, out_header: Path) -> None:
    svle_root = sssv / "tools" / "svle"
    sys.path.insert(0, str(svle_root))
    import svle.unpack as svle_unpack

    spec = importlib.util.spec_from_file_location("rncu_host", sssv / "tools" / "rncu.py")
    rncu = importlib.util.module_from_spec(spec)
    with contextlib.redirect_stdout(io.StringIO()):
        spec.loader.exec_module(rncu)

    def rnc_unpack(chunk: bytes) -> bytes:
        with contextlib.redirect_stdout(io.StringIO()):
            u = rncu.RncUnpackerMethod1(chunk)
            out = bytes(u.unpack())
        usize = be32(chunk, 4)
        if len(out) != usize:
            raise ValueError("RNC usize mismatch %d != %d" % (len(out), usize))
        return out

    def slice_bytes(name: str) -> tuple[int, bytes]:
        sa = "_" + name + "SegmentRomStart"
        sb = "_" + name + "SegmentRomEnd"
        start = values[sa]
        end = values[sb]
        return start, rom[start:end]

    level_start, level_blob = slice_bytes("levels_INTRO")
    stream = rnc_unpack(level_blob)
    sections = {}
    p = 0
    order = []
    while p < len(stream):
        t = stream[p]
        p += 1
        if t == 3:
            order.append(3)
            break
        if stream[p:p + 3] == b"RNC":
            csize = be32(stream, p + 8)
            payload = rnc_unpack(stream[p:p + 18 + csize])
            p += 18 + csize
        else:
            n = be32(stream, p)
            payload = stream[p + 4:p + 4 + n]
            p += 4 + n
        sections[t] = payload
        order.append(t)
    if order != [12, 11, 9, 4, 0, 1, 2, 5, 7, 6, 10, 13, 14, 15, 3]:
        raise ValueError("unexpected INTRO order " + repr(order))

    # .dat
    dat_wire = sections[12]
    if len(dat_wire) != 0xA0:
        raise ValueError("unexpected .dat length %d" % len(dat_wire))
    svle_dat = svle_unpack.unpack_datatype_12(dat_wire)
    dat_expected = bytearray(dat_wire)
    swap_offsets = [off for off, _, _ in DAT_DEFINED_FIELDS]
    for off in swap_offsets:
        swap16_open(dat_expected, off)
    for off, name, fmt in DAT_DEFINED_FIELDS:
        raw_value = be16(dat_wire, off)
        if fmt == "h" and raw_value >= 0x8000:
            raw_value -= 0x10000
        if raw_value != svle_dat[name]:
            raise ValueError(".dat oracle mismatch at %#x %s: %r != %r" %
                             (off, name, raw_value, svle_dat[name]))
    # opaque padding must remain byte-identical
    opaque_offsets = (list(range(0x24, 0x40)) + list(range(0x44, 0x4C)) +
                      list(range(0x54, 0xA0)))
    for off in opaque_offsets:
        if dat_expected[off] != dat_wire[off]:
            raise ValueError("opaque .dat byte changed at %#x" % off)

    # .mat after the real terrain_map consumer mutations
    mat_wire = sections[11]
    if len(mat_wire) != 3072:
        raise ValueError("unexpected .mat length")
    mat_expected = bytearray(mat_wire)
    mat_expected[240 * 12 + 1] = 0xFF
    mat_expected[240 * 12 + 2] = 0xFF
    mat_expected[241 * 12 + 1] = 0xFF
    mat_expected[241 * 12 + 2] = 0x00
    mat_expected[242 * 12 + 1] = 0xFF
    mat_expected[242 * 12 + 2] = 0xFF

    # .map -> D_803C0740 final state after the real terrain_map consumer
    map_wire = sections[9]
    if len(map_wire) != 65 * 97 * 8:
        raise ValueError("unexpected .map length")
    grid = bytearray((72 + 1) * (128 + 1) * 8)
    for i in range(65):
        for j in range(97):
            src = (i * 97 + j) * 8
            dst = ((i + 4) * 129 + (j + 8)) * 8
            grid[dst:dst + 8] = map_wire[src:src + 8]
    for i in range(72):
        for j in range(128):
            idx = (i * 129 + j) * 8 + 6
            grid[idx] = (grid[idx] * 2) & 0xFF
    for j in range(128):
        for i in (0, 1, 2, 3, 69, 70, 71, 72):
            grid[(i * 129 + j) * 8 + 0] = 0xFF
    for i in range(72):
        grid[(i * 129 + 8) * 8 + 1] = 0x80
        grid[(i * 129 + 7) * 8 + 3] = 0xF0
        grid[(i * 129 + 7) * 8 + 5] |= 0x88
        grid[(i * 129 + 104) * 8 + 1] = 0x80
        grid[(i * 129 + 104) * 8 + 3] = 0xF0
        grid[(i * 129 + 104) * 8 + 5] |= 0x44

    # .cmd expected native destination (zero-initialized, exactly command bytes)
    cmd_wire = sections[4]
    bc = be16(cmd_wire, 0)
    if bc != len(cmd_wire) or (bc - 2) % 10:
        raise ValueError("bad .cmd framing")
    svle_cmd = svle_unpack.unpack_datatype_4(cmd_wire)
    cmd_count = (bc - 2) // 10
    if svle_cmd["command_count"] != cmd_count:
        raise ValueError("SVLE .cmd count mismatch")
    cmd_expected = bytearray(16660)
    for i in range(cmd_count):
        raw = cmd_wire[2 + i * 10:2 + (i + 1) * 10]
        cmd_expected[i * 10:(i + 1) * 10] = decode_command_record(raw)

    # .cob and .can expected consumer records
    cob_wire = sections[0]
    svle_cob = svle_unpack.unpack_datatype_0(cob_wire)
    if len(svle_cob) != 7:
        raise ValueError("unexpected cob count")
    can_wire = sections[1]
    svle_can = svle_unpack.unpack_datatype_1(can_wire)
    if len(svle_can) != 7:
        raise ValueError("unexpected can count")

    # .rng -> gLevelRegions native
    rng_wire = sections[5]
    rng_count = be16(rng_wire, 0)
    if len(rng_wire) != 2 + rng_count * 8:
        raise ValueError("bad .rng length")
    regions_expected = bytearray(65 * 8)
    for i in range(rng_count):
        rec = bytearray(rng_wire[2 + i * 8:2 + (i + 1) * 8])
        swap16_open(rec, 6)
        regions_expected[i * 8:(i + 1) * 8] = rec
    regions_expected[rng_count * 8 + 2] = 245
    regions_expected[rng_count * 8 + 5] = 245
    svle_rng = svle_unpack.unpack_datatype_5(rng_wire)
    if len(svle_rng) != rng_count:
        raise ValueError("SVLE .rng count mismatch")

    # .paf -> gWaypointPathBuffer
    paf_wire = sections[6]
    paf_count = be16(paf_wire, 0)
    q = 2
    paf_records = []
    for _ in range(paf_count):
        length = paf_wire[q]
        q += 1
        pts = []
        for _ in range(length):
            pts.append(tuple(paf_wire[q:q + 3]))
            q += 3
        paf_records.append(pts)
    paf_used = q - 2
    if paf_used > 1100:
        raise ValueError("paf exceeds buffer")
    paf_expected = bytearray(1100)
    paf_expected[:paf_used] = paf_wire[2:2 + paf_used]
    svle_paf = svle_unpack.unpack_datatype_6(paf_wire)
    if [[tuple(p) for p in rec] for rec in svle_paf] != paf_records:
        raise ValueError("SVLE .paf mismatch")

    # .cam -> struct105/struct074 native arrays
    cam_wire = sections[13]
    cam_count = be16(cam_wire, 0)
    if len(cam_wire) != 2 + cam_count * 8 + cam_count * 20:
        raise ValueError("bad .cam length")
    svle_cam = svle_unpack.unpack_datatype_13(cam_wire)
    cam_a_expected = bytearray(128 * 8)
    cam_a_expected[:cam_count * 8] = cam_wire[2:2 + cam_count * 8]
    cam_b_start = 2 + cam_count * 8
    cam_b_expected = bytearray(128 * 20)
    for i in range(cam_count):
        rec_wire = cam_wire[cam_b_start + i * 20:cam_b_start + (i + 1) * 20]
        rec = bytearray(rec_wire)
        for off in range(4, 20, 2):
            swap16_open(rec, off)
        cam_b_expected[i * 20:(i + 1) * 20] = rec
        for name, off in (("unk4", 4), ("unk6", 6), ("unk8", 8), ("unkA", 10),
                          ("unkC", 12), ("unkE", 14), ("unk10", 16), ("unk12", 18)):
            native_value = rec[off] | (rec[off + 1] << 8)
            if native_value != svle_cam[1][i][name]:
                raise ValueError("SVLE .cam B mismatch %s[%d]: %d != %d" %
                                 (name, i, native_value, svle_cam[1][i][name]))

    # type 14 / type 15
    t14_wire = sections[14]
    t14_expected = bytearray(t14_wire)
    for i in range(0, len(t14_expected), 4):
        value = be32(t14_wire, i)
        t14_expected[i] = value & 0xFF
        t14_expected[i + 1] = (value >> 8) & 0xFF
        t14_expected[i + 2] = (value >> 16) & 0xFF
        t14_expected[i + 3] = (value >> 24) & 0xFF
    t15_wire = sections[15]
    t15_count = be16(t15_wire, 0)
    t15_expected = bytearray(512)
    if len(t15_wire) != 2 + t15_count * 8:
        raise ValueError("bad type15 length")
    t15_expected[:t15_count * 8] = t15_wire[2:2 + t15_count * 8]

    # geometry (struct102 records) in-place field decode
    geo_wire = sections[10]
    geo_expected = bytearray(geo_wire)
    off = 0
    cells = 0
    faces = 0
    while cells < 24:
        if off + 52 > len(geo_wire):
            raise ValueError("truncated geometry")
        flags = be16(geo_wire, off)
        put_le16(geo_expected, off, flags)
        for k in range(4):
            base = off + 4 + k * 12
            for foff in (0, 2, 8):
                swap16_open(geo_expected, base + foff)
        faces += 1
        off += 52
        if flags & 2:
            cells += 1
    if cells != 24:
        raise ValueError("geometry cell count %d" % cells)
    if faces * 52 + 4 != len(geo_wire):
        raise ValueError("geometry shape changed: faces=%d len=%d" % (faces, len(geo_wire)))
    if any(geo_wire[faces * 52:]):
        raise ValueError("geometry trailing bytes nonzero")

    # textures -> D_800BA760 final buffer
    tex_buf = bytearray((40 * 0xAB8) + (15 * 0x800))
    tex_steps = [
        ("img_levels_europe_rgba16_mipmap", 0),
        ("img_levels_europe_ia16_mipmap", 32 * 0xAB8),
        ("img_levels_europe_rgba16_regular", 40 * 0xAB8 + 5 * 0x800),
        ("img_levels_THE_ENGINE_ROOM_mipmap", 20 * 0xAB8),
        ("img_levels_THE_ENGINE_ROOM_regular", 40 * 0xAB8),
    ]
    expected_dma = [(level_start, len(level_blob), 0)]
    for name, dst_off in tex_steps:
        src_start, src_blob = slice_bytes(name)
        unpacked = rnc_unpack(src_blob)
        if dst_off + len(unpacked) > len(tex_buf):
            raise ValueError("texture %s overflows D_800BA760" % name)
        tex_buf[dst_off:dst_off + len(unpacked)] = unpacked
        expected_dma.append((src_start, len(src_blob), 0))
    obj_start, obj_blob = slice_bytes("DMA_INTRO")
    expected_dma.append((obj_start, len(obj_blob), 1))
    model_start, model_blob = slice_bytes("model_collision_rnc")
    expected_dma.append((model_start, len(model_blob), 0))
    if gfxspecific_bytes >= len(obj_blob):
        gfx_buf = bytearray(gfxspecific_bytes)
        gfx_buf[:len(obj_blob)] = obj_blob
        gfx_hash = fnv1a64(bytes(gfx_buf))
    else:
        gfx_hash = 0
    tex_hash = fnv1a64(bytes(tex_buf))
    grid_hash = fnv1a64(bytes(grid))

    # D_803F2D50 runtime-only survivor sentinel values checked by the C test.
    lines = [
        "/* Generated at test time from the verified local ROM and pinned sources; not tracked. */",
        "#ifndef EXPECTED_INTRO_H",
        "#define EXPECTED_INTRO_H",
        "#include <stdint.h>",
        "#define EXPECTED_GFXSPECIFIC_CAPACITY %du" % gfxspecific_bytes,
        "#define EXPECTED_OBJECT_SPAN %du" % len(obj_blob),
        "#define EXPECTED_CMD_COUNT %d" % cmd_count,
        "#define EXPECTED_FACES %d" % faces,
        "#define EXPECTED_LEVEL_SOURCE_FOVY %d" % svle_dat["sourceFovY"],
        "#define EXPECTED_LEVEL_TEXTURE_BANK %d" % svle_dat["textureBank"],
        "#define EXPECTED_LEVEL_SEGMENT %d" % svle_dat["segment"],
        "#define EXPECTED_LEVEL_NEAR_CLIP %d" % svle_dat["nearClip"],
        "#define EXPECTED_LEVEL_FAR_CLIP %d" % svle_dat["farClip"],
        "#define EXPECTED_LEVEL_ANIMAL_ID %d" % svle_dat["startingAnimalId"],
        "#define EXPECTED_LEVEL_PRIM_DEPTH %d" % svle_dat["primDepthOffset"],
        "#define EXPECTED_TEXTURE_HASH 0x%016XULL" % tex_hash,
        "#define EXPECTED_GFXSPECIFIC_HASH 0x%016XULL" % gfx_hash,
        "#define EXPECTED_GRID_HASH 0x%016XULL" % grid_hash,
        "#define EXPECTED_DMA_COUNT %d" % len(expected_dma),
    ]
    lines += ["static const unsigned char expected_dat_prefix[160] = {"]
    for i in range(0, 160, 20):
        lines.append("  " + ",".join("0x%02X" % b for b in dat_expected[i:i + 20]) + ",")
    lines.append("};")
    lines += format_byte_array("expected_commands", bytes(cmd_expected))
    lines += format_byte_array("expected_mat_final", bytes(mat_expected))
    lines += format_byte_array("expected_regions", bytes(regions_expected))
    lines += format_byte_array("expected_waypoint_buffer", bytes(paf_expected))
    lines += format_byte_array("expected_cam_a", bytes(cam_a_expected))
    lines += format_byte_array("expected_cam_b", bytes(cam_b_expected))
    lines += format_byte_array("expected_type14", bytes(t14_expected))
    lines += format_byte_array("expected_type15", bytes(t15_expected))
    lines += format_byte_array("expected_geometry", bytes(geo_expected))
    lines.append("typedef struct { uint32_t offset; uint32_t bytes; int dest_kind; } ExpectedDma;")
    lines.append("static const ExpectedDma expected_dma[%d] = {" % len(expected_dma))
    for off_, bytes_, kind in expected_dma:
        lines.append("  {0x%Xu, %du, %d}," % (off_, bytes_, kind))
    lines.append("};")
    lines.append("typedef struct { int id, x, z, y, zrot, angle, scale, unkc, unk15, unk12, cmd_len, cmd_ref; } ExpectedCob;")
    lines.append("static const ExpectedCob expected_cobs[%d] = {" % len(svle_cob))
    for e in svle_cob:
        lines.append("  {%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d}," % (
            e["id"], e["x"], e["z"], e["y"], e["zRotation"], e["angle"],
            e["scale"], e["unkC"], e["unk15"], e["unk12"], e["commandsLength"],
            e["commandReferenceIdx"]))
    lines.append("};")
    lines.append("typedef struct { int id, x, z, y, rotation, health, unkc, unke; } ExpectedCan;")
    lines.append("static const ExpectedCan expected_cans[%d] = {" % len(svle_can))
    for e in svle_can:
        lines.append("  {%d, %d, %d, %d, %d, %d, %d, %d}," % (
            e["id"], e["x"], e["z"], e["y"], e["rotation"], e["health"],
            e["unkC"], e["unkE"]))
    lines.append("};")
    load_calls = []
    for e in svle_cob:
        if e["commandReferenceIdx"] != 0:
            load_calls.append((e["commandReferenceIdx"] - 1, e["commandsLength"]))
    for e in svle_can:
        if e["unkC"] != 0:
            load_calls.append((e["unkC"] - 1, 0))
    lines.append("#define EXPECTED_LOAD_CALL_COUNT %d" % len(load_calls))
    lines.append("typedef struct { int command_index; int count; } ExpectedLoadCall;")
    lines.append("static const ExpectedLoadCall expected_load_calls[%d] = {" % len(load_calls))
    for idx, count in load_calls:
        lines.append("  {%d, %d}," % (idx, count))
    lines.append("};")
    lines.append("#endif")
    out_header.write_text("\n".join(lines) + "\n", encoding="ascii")
    print("oracle: dat seg=%d fb=%d fov=%d near=%d far=%d; cmd_count=%d; "
          "faces=%d; tex_hash=0x%016X; gfx_cap=%d span=%d gfx_hash=0x%016X; "
          "grid_hash=0x%016X" % (
              svle_dat["segment"], svle_dat["textureBank"], svle_dat["sourceFovY"],
              svle_dat["nearClip"], svle_dat["farClip"], cmd_count, faces,
              tex_hash, gfxspecific_bytes, len(obj_blob), gfx_hash, grid_hash))


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--rom", default=str(ROM))
    parser.add_argument("--root", default=str(REPO / "out" / "native" / "tests" / "level_loader_host"))
    parser.add_argument("--compile-only", action="store_true")
    parser.add_argument("--mode", choices=["canary", "asan"], default="canary")
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    rom_path = Path(args.rom).resolve()
    if hashlib.sha256(rom_path.read_bytes()).hexdigest().upper() != ROM_SHA256:
        raise SystemExit("verified ROM SHA-256 mismatch")
    root = Path(args.root).resolve()
    out_root = (REPO / "out").resolve()
    if root == out_root or not root.is_relative_to(out_root):
        raise SystemExit("--root must stay inside %s (got %s)" % (out_root, root))
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)

    stage = root / "stage"
    run([sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO), "--overlay2-linked"])

    rom_stage = root / "rom_stage"
    run([sys.executable, str(TOOLS / "gen_rom_segments.py"),
         "--sssv", str(sssv), "--rom", str(rom_path),
         "--out-dir", str(rom_stage), "--all-images", "--overlay2-linked",
         "--expected-sha256", ROM_SHA256, "--expected-xxh3", ROM_XXH3_64])
    values = parse_segments(rom_stage / "sssvnx_rom_segments.s")

    include_dir = root / "include"
    shutil.copytree(stage / "include", include_dir)
    write_shadow_ld_header(stage / "include" / "ld_symbols.us.h",
                           include_dir / "ld_symbols.us.h", values)

    rom = rom_path.read_bytes()
    write_rom_slices(root / "rom_slices.c", values, rom)

    loader_sources = []
    staged_loader = stage / "src.us" / "overlay2_72C680.c"
    loader_sources.append(staged_loader if staged_loader.is_file()
                          else sssv / "src.us" / "overlay2_72C680.c")
    staged_rnc = stage / "src.us" / "core" / "rnc.c"
    loader_sources.append(staged_rnc if staged_rnc.is_file()
                          else sssv / "src.us" / "core" / "rnc.c")
    staged_string = stage / "src.us" / "core" / "string.c"
    loader_sources.append(staged_string if staged_string.is_file()
                          else sssv / "src.us" / "core" / "string.c")
    loader_sources.append(sssv / "src.us" / "sssv" / "terrain_map.c")
    if (REPO / "switch" / "native" / "src" / "level_compat.c").is_file():
        loader_sources.append(REPO / "switch" / "native" / "src" / "level_compat.c")

    if args.mode == "canary":
        defs = ["/DTEST_GUARD"]
    else:
        defs = []
    gfxspecific_src = stage / "src.us" / "buffers" / "gfxspecific.c"
    if not gfxspecific_src.is_file():
        gfxspecific_src = sssv / "src.us" / "buffers" / "gfxspecific.c"
    gfx_text = gfxspecific_src.read_text(encoding="utf-8", errors="replace")
    gfxspecific_match = re.search(r"u8\s+gfxspecific\[([^]]+)\]", gfx_text)
    if not gfxspecific_match:
        raise SystemExit("gfxspecific definition not found in " + str(gfxspecific_src))
    gfxspecific_bytes = int(gfxspecific_match.group(1).strip(), 0)
    print("gfxspecific capacity for host test: %d (0x%x) from %s" % (
        gfxspecific_bytes, gfxspecific_bytes, gfxspecific_src))
    defs += [
        "/D_CRT_FUNCTIONS_REQUIRED=0", "/D__SWITCH__", "/D_LANGUAGE_C",
        "/D_FINALROM", "/DF3DEX_GBI", "/DWIN32", "/DSSSV", "/DVERSION_US",
        "/DNON_MATCHING", "/DAVOID_UB",
        "/DSSSVNX_TEST_GFXSPECIFIC_BYTES=%d" % gfxspecific_bytes,
        "/Dstrcat=sssvnx_game_strcat", "/Dstrcpy=sssvnx_game_strcpy",
        "/Dstrncpy=sssvnx_game_strncpy", "/Dstrcmp=sssvnx_game_strcmp",
        "/Drand=sssvnx_game_rand",
    ]
    generate_expected(sssv, values, rom, gfxspecific_bytes, root / "expected_intro.h")
    includes = [
        "/I", q(include_dir / "2.0I"), "/I", q(include_dir / "2.0I" / "PR"),
        "/I", q(REPO / "switch" / "native" / "compat"),
        "/I", q(include_dir), "/I", q(sssv / "src.us"),
        "/I", q(sssv / "src.us" / "core"),
        "/I", q(sssv / "src.us" / "libultra" / "audio"),
        "/I", q(root),
    ]
    forced = [
        "/FI", q(REPO / "switch" / "native" / "compat" / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
        "/FI", q(REPO / "switch" / "native" / "compat" / "sssvnx_gbi_compat.h"),
    ]
    common = ["/nologo", "/c", "/Gy", "/std:c17"] + defs + includes + forced
    if args.compile_only:
        obj = root / "loader.obj"
        cmd = ["cl"] + common + ["/Fo:" + q(obj), q(loader_sources[0])]
        lines = ["@echo off", 'call "%s" >nul' % VCVARS, " ".join(cmd),
                 "if errorlevel 1 exit /b 1", "exit /b 0"]
        batch = root / "compile.bat"
        batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
        proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace")
        print(proc.stdout)
        return proc.returncode

    sources = [(src, []) for src in loader_sources]
    sources.append((root / "rom_slices.c", []))
    sources.append((TESTS / "level_loader_host_doubles.c", []))
    sources.append((TESTS / "level_loader_host_test.c", []))
    asan = args.mode == "asan"
    sanitize = ["/fsanitize=address", "/Zi", "/Od"] if asan else []
    objects = []
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    for index, (src, extra) in enumerate(sources):
        obj = root / ("obj_%02d_%s.obj" % (index, Path(src).stem))
        cmd = ["cl"] + common + sanitize + extra + ["/Fo:" + q(obj), q(src)]
        lines.append(" ".join(cmd))
        lines.append("if errorlevel 1 exit /b 1")
        objects.append(obj)
    exe = root / ("level_loader_host_%s.exe" % args.mode)
    lines.append(" ".join(["cl", "/nologo"] + sanitize + ["/Fe:" + q(exe)] +
                          [q(o) for o in objects] + ["/link", "/OPT:REF"]))
    lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")
    batch = root / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(root),
                          stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          text=True, encoding="utf-8", errors="replace")
    print(proc.stdout)
    if proc.returncode != 0:
        return proc.returncode
    env = os.environ.copy()
    if asan:
        roots = list(Path(r"C:\Program Files (x86)\Microsoft Visual Studio").glob(
            "*/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"))
        bin_dir = next((r for r in roots if (r / "clang_rt.asan_dynamic-x86_64.dll").is_file()), None)
        if bin_dir is None:
            raise SystemExit("MSVC ASan runtime DLL directory not found")
        env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
    run_proc = subprocess.run([str(exe), str(rom_path)], cwd=str(root),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace", env=env)
    print(run_proc.stdout)
    return run_proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
