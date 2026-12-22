#!/usr/bin/env python3
"""Build and run the portable runtime-asset + O2R archive host regression.

Uses the current generated stage asset table (metadata only) and the verified
local ROM.  Generates host BSS stub symbols and verifies:
  * the C asset decoder against an independent Python reference decoder,
  * archive build/validate/open/apply and corruption rejection,
  * transactional store boot/rebuild/backup-recovery behavior.
"""
from __future__ import annotations

import json
import re
import shlex
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
ROM = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
ROOT = REPO / "out" / "native" / "tests" / "runtime_assets"
STAGES = [
    REPO / "out" / "native" / "staged" / "sssv-s67-final",
    REPO / "out" / "native" / "staged" / "s63-pin",
    REPO / "out" / "native" / "staged" / "sssv-s56",
    REPO / "out" / "native" / "staged" / "sssv-s56-audio",
    REPO / "out" / "native" / "staged" / "sssv",
]
GOLDEN_DIGEST = "B591A01E708B0456"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def le16(v):
    return struct.pack("<H", v & 0xFFFF)


def le32(v):
    return struct.pack("<I", v & 0xFFFFFFFF)


def be16(b):
    return (b[0] << 8) | b[1]


def be32(b):
    return int.from_bytes(b, "big")


def decode_elem(ek, raw):
    if ek == 1:
        return raw
    if ek in (2, 3):
        return b"".join(le16(be16(raw[i:i + 2])) for i in range(0, len(raw), 2))
    if ek in (4, 5):
        return b"".join(le32(be32(raw[i:i + 4])) for i in range(0, len(raw), 4))
    if ek == 6:
        out = bytearray()
        for i in range(0, len(raw), 6):
            out += b"".join(le16(be16(raw[i + j:i + j + 2])) for j in (0, 2, 4))
        return bytes(out)
    if ek == 7:
        out = bytearray()
        for i in range(0, len(raw), 8):
            c = raw[i:i + 8]
            out += le32(be32(c[0:4])) + le16(be16(c[4:6])) + b"\0\0"
        return bytes(out)
    if ek == 8:
        out = bytearray()
        for i in range(0, len(raw), 24):
            c = raw[i:i + 24]
            out += (le16(be16(c[0:2])) + c[2:4] + le16(be16(c[4:6])) +
                    c[6:7] + c[7:11] + c[11:14] + le16(be16(c[14:16])) +
                    le16(be16(c[16:18])) + c[18:24])
        return bytes(out)
    if ek == 9:
        return b"".join(le16(be16(raw[i:i + 2])) for i in range(0, len(raw), 2))
    raise ValueError(ek)


def reference_assets(meta, rom):
    """Return list of (name, capacity, bytes_with_pointer_fields_zeroed)."""
    typed = meta["typed_recipes"]
    obj_recipes = meta["object_recipes"]
    rig_recipes = meta["rig_recipes"]
    out = []
    for d in meta["descriptors"]:
        kind = d["kind"]
        cap = d["capacity"]
        buf = bytearray(cap)
        off = d["rom_offset"]
        size = d["size"]
        if kind == 1 or kind in (7, 9, 14):  # RAW8 / image raw/bin/glyph
            buf[0:size] = rom[off:off + size]
        elif kind == 2:  # BE16
            buf[0:size] = decode_elem(3, rom[off:off + size])
        elif kind == 3:  # Vtx
            out_v = bytearray()
            raw = rom[off:off + size]
            for i in range(0, len(raw), 16):
                c = raw[i:i + 16]
                out_v += b"".join(le16(be16(c[j:j + 2]))
                                  for j in (0, 2, 4, 6, 8, 10)) + c[12:16]
            buf[0:size] = out_v
        elif kind == 4:  # Gfx
            raw = rom[off:off + size]
            out_g = bytearray()
            for i in range(0, len(raw), 8):
                out_g += le32(be32(raw[i:i + 4])) + le32(be32(raw[i + 4:i + 8]))
            if d["flags"] & 1:
                out_g[0:4] = le32(0x0400144F)
            buf[0:size] = out_g
        elif kind == 5:  # RigKeyframe
            buf[0:size] = decode_elem(9, rom[off:off + size])
        elif kind == 6:  # DemoInput
            raw = rom[off:off + size]
            out_d = bytearray()
            for i in range(0, len(raw), 6):
                c = raw[i:i + 6]
                out_d += le16(be16(c[0:2])) + c[2:4] + le16(be16(c[4:6]))
            buf[0:size] = out_d
        elif kind == 8:  # RNC image (dynamic length)
            comp = be32(rom[off + 8:off + 12])
            n = 18 + comp
            if n > cap:
                raise ValueError("RNC exceeds capacity: " + d["name"])
            buf[0:n] = rom[off:off + n]
        elif kind == 10:  # ZERO placeholder
            pass
        elif kind == 11:  # TYPED
            r = typed[d["aux"]]
            raw = rom[r["rom_offset"]:r["rom_offset"] + r["size"]]
            dec = decode_elem(r["elem_kind"], raw)
            buf[0:len(dec)] = dec
        elif kind == 12:  # OBJECTDATA (scalar bytes; pointer fields zeroed)
            r = obj_recipes[d["aux"]]
            raw = rom[r["rom_offset"]:r["rom_offset"] + r["count"] * 0x9C]
            for row in range(r["count"]):
                s = raw[row * 0x9C:(row + 1) * 0x9C]
                b = row * 0xB8

                def be16_r(rp):
                    return struct.unpack_from(">H", s, rp)[0]

                def be32_r(rp):
                    return struct.unpack_from(">I", s, rp)[0]

                struct.pack_into("<H", buf, b + 0, be16_r(0x00))
                buf[b + 2] = s[2]
                buf[b + 3] = s[3]
                struct.pack_into("<I", buf, b + 0x20, be32_r(0x10))
                buf[b + 0x24] = s[0x14]
                buf[b + 0x25] = s[0x15]
                struct.pack_into("<H", buf, b + 0x26, be16_r(0x16))
                struct.pack_into("<H", buf, b + 0x30, be16_r(0x1C))
                struct.pack_into("<H", buf, b + 0x32, be16_r(0x1E))
                for w in range(20):
                    struct.pack_into("<I", buf, b + 0x34 + w * 4,
                                     be32_r(0x20 + w * 4))
                for dst, src in ((0x84, 0x70), (0x86, 0x72), (0x88, 0x74),
                                 (0x8A, 0x76), (0x8C, 0x78), (0x8E, 0x7A),
                                 (0x90, 0x7C), (0x92, 0x7E), (0x94, 0x80)):
                    struct.pack_into("<H", buf, b + dst, be16_r(src))
                buf[b + 0x96] = s[0x82]
                buf[b + 0x97] = s[0x83]
                for dst, src in ((0xA0, 0x88), (0xA1, 0x89), (0xA2, 0x8A),
                                 (0xA3, 0x8B), (0xA4, 0x8C), (0xA5, 0x8D)):
                    buf[b + dst] = s[src]
                struct.pack_into("<H", buf, b + 0xA6, be16_r(0x8E))
                for dst, src in ((0xA8, 0x90), (0xA9, 0x91), (0xAA, 0x92),
                                 (0xAB, 0x93), (0xAC, 0x94), (0xAD, 0x95),
                                 (0xAE, 0x96), (0xAF, 0x97), (0xB0, 0x98),
                                 (0xB1, 0x99)):
                    buf[b + dst] = s[src]
                struct.pack_into("<H", buf, b + 0xB2, be16_r(0x9A))
        elif kind == 13:  # RIGANIM (leading + track counts; pointers zeroed)
            r = rig_recipes[d["aux"]]
            raw = rom[r["rom_offset"]:r["rom_offset"] + 84]
            leading = struct.unpack_from(">H", raw, 0)[0]
            struct.pack_into("<H", buf, 0, leading)
            for ti in range(10):
                cnt = struct.unpack_from(">H", raw, 4 + ti * 8 + 4)[0]
                struct.pack_into("<H", buf, 8 + ti * 16 + 8, cnt)
        else:
            raise ValueError(f"unknown kind {kind}")
        out.append((d["name"], cap, bytes(buf)))
    return out


def masked_digest(items):
    h = 1469598103934665603
    mask = (1 << 64) - 1
    for name, cap, data in items:
        for b in name.encode("ascii"):
            h ^= b
            h = (h * 1099511628211) & mask
        for b in struct.pack("<I", cap):
            h ^= b
            h = (h * 1099511628211) & mask
        for b in data:
            h ^= b
            h = (h * 1099511628211) & mask
    return f"{h:016X}"


def main() -> int:
    if not ROM.is_file():
        print("SKIP: authorized local ROM missing at %s" % ROM)
        return 77
    stage = next((s for s in STAGES if (s / "assets" / "sssvnx_asset_table.json").is_file()), None)
    if stage is None:
        print("SKIP: generated runtime asset stage missing")
        return 77
    meta_path = stage / "assets" / "sssvnx_asset_table.json"
    meta = json.loads(meta_path.read_text(encoding="utf-8"))
    rom = ROM.read_bytes()

    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    stage_dir = ROOT / "stage"
    stage_dir.mkdir()
    (ROOT / "work").mkdir()
    # Copy only metadata inputs needed by gen_runtime_assets.py.
    (stage_dir / "assets").mkdir()
    (stage_dir / "src").mkdir()
    (stage_dir / "src.us" / "data").mkdir(parents=True)
    for rel in ("assets/assets.json", "rom/rom_assets.json"):
        src = stage / rel
        dst = stage_dir / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    gen = subprocess.run(
        [sys.executable, str(REPO / "switch" / "native" / "tools" / "gen_runtime_assets.py"),
         "--sssv", str(REPO.parent / "sssv-native" / "sssv"),
         "--rom", str(ROM), "--stage", str(stage_dir),
         "--table", str(stage_dir / "rom" / "rom_assets.json"),
         "--assets", str(stage_dir / "assets" / "assets.json"),
         "--groups", "all"],
        capture_output=True, text=True)
    if gen.returncode != 0:
        print(gen.stdout)
        print(gen.stderr, file=sys.stderr)
        return gen.returncode
    table_c = stage_dir / "assets" / "sssvnx_asset_table.c"
    table_json = stage_dir / "assets" / "sssvnx_asset_table.json"
    meta = json.loads(table_json.read_text(encoding="utf-8"))
    expected = masked_digest(reference_assets(meta, rom))
    if expected != GOLDEN_DIGEST:
        print(f"FAIL: golden digest mismatch expected={expected} pinned={GOLDEN_DIGEST}",
              file=sys.stderr)
        return 1
    # Regenerated deterministic outputs must match the staged generated files.
    for rel in ("assets/sssvnx_asset_table.c",
                "assets/sssvnx_asset_table.json",
                "assets/sssvnx_game_assets.c",
                "src/sssvnx_terminal_data_7C79C0.c",
                "src/sssvnx_runtime_data.c"):
        src_file = stage / rel
        gen_file = stage_dir / rel
        if not src_file.is_file() or src_file.read_bytes() != gen_file.read_bytes():
            print(f"FAIL: regenerated output differs from stage: {rel}", file=sys.stderr)
            return 1

    # Use the generated image bank/alias definitions in the linked host test so
    # relative image-slot addressing is exercised with real symbol addresses.
    game_assets_c = stage_dir / "assets" / "sssvnx_game_assets.c"
    game_assets_text = game_assets_c.read_text(encoding="utf-8")
    image_defined = set(re.findall(
        r"unsigned char ([A-Za-z_]\w*)\[", game_assets_text))
    image_defined |= set(re.findall(
        r"\.set ([A-Za-z_]\w*),", game_assets_text))
    if "img_D_0102F010_688E0_rgba16__png" not in image_defined:
        print("FAIL: generated image bank missing wreck/Evo base symbol",
              file=sys.stderr)
        return 1

    # Host BSS stub symbols for every non-image extern referenced by the table.
    text = table_c.read_text(encoding="utf-8")
    externs = re.findall(r"^extern unsigned char ([A-Za-z_]\w*)\[\];$", text, re.M)
    if not externs:
        print("FAIL: no extern symbols found in generated asset table", file=sys.stderr)
        return 1
    caps = {d["dest"]: d["capacity"] for d in meta["descriptors"]}
    stub = ["/* Generated host BSS stubs for runtime asset host test. */",
            "#include <stddef.h>", "#include <stdint.h>", ""]
    for name in externs:
        if name in image_defined:
            continue
        if name in caps:
            stub.append(f"unsigned char {name}[{max(1, caps[name])}];")
        else:
            stub.append(f"unsigned char {name}[16];")
    stub_path = ROOT / "host_stub_symbols.c"
    stub_path.write_text("\n".join(stub) + "\n", encoding="utf-8", newline="\n")

    exe = ROOT / "runtime_assets_host_test"
    q = lambda p: shlex.quote(wsl_path(p))
    # Build command without a stray source placeholder.
    cmd = (
        "gcc -std=c17 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation "
        "-DSSSVNX_ARCHIVE_TEST_HOOK=1 "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        "-fno-omit-frame-pointer -I%s %s %s %s %s %s %s %s -o %s && %s %s %s %s"
        % (
            q(SRC), q(SRC / "sssvnx_assets.c"), q(SRC / "sssvnx_fs.c"),
            q(SRC / "sssvnx_archive.c"), q(game_assets_c),
            q(stub_path), q(table_c), q(TESTS / "runtime_assets_host_test.c"),
            q(exe), q(exe), q(ROM), q(ROOT / "work"), quote_arg(expected),
        )
    )
    proc = subprocess.run(["wsl", "bash", "-lc", cmd],
                          capture_output=True, text=True)
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    if proc.returncode != 0:
        return proc.returncode
    # Independent stdlib ZIP reader compatibility check (libzip/O2R-compatible
    # STORE container + versioned manifest).
    store = ROOT / "work" / "store.o2r"
    with zipfile.ZipFile(store, "r") as archive:
        bad = archive.testzip()
        names = archive.namelist()
        expected_entries = meta["count"] + 2
        manifest = json.loads(archive.read("manifest.json").decode("utf-8"))
        checks = [
            (bad is None, f"zip CRC failure: {bad}"),
            (len(names) == expected_entries, (len(names), expected_entries)),
            (manifest["format"] == "sssvnx-o2r" and
             manifest["format_version"] == 2 and
             isinstance(manifest["name"], str) and manifest["name"] and
             isinstance(manifest["version"], str) and manifest["version"],
             "manifest SDK-compatible name/version plus format_version"),
            (manifest["code_version"] == 1, "manifest code_version"),
            (manifest["asset_count"] == meta["count"], "manifest count"),
            (manifest["rom_sha256"] == meta["rom_sha256"], "manifest rom sha"),
            (names[0] == "assets/" + meta["descriptors"][0]["name"],
             "first asset entry name"),
            (names[-2:] == ["manifest.bin", "manifest.json"],
             "manifest entry order"),
        ]
        for ok, detail in checks:
            if not ok:
                print(f"ZIP_COMPAT: FAIL {detail}", file=sys.stderr)
                return 1
    print("ZIP_COMPAT: PASS entries=%d format=sssvnx-o2r version=2" % expected_entries)
    return 0


def quote_arg(value: str) -> str:
    return shlex.quote(value)


if __name__ == "__main__":
    raise SystemExit(main())
