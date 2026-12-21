#!/usr/bin/env python3
"""Generate payload-free BSS skeletons and runtime extraction metadata.

All original game data bytes live in the verified US 1.0 ROM or in a validated
local O2R archive built from it.  This tool rewrites every build-owned generated
data unit so it contains only uninitialized (BSS) storage, symbol bindings and
compact extraction recipes.  No ROM-derived bytes are emitted into C objects.

Outputs (all under the build-owned stage):
  * src/sssvnx_runtime_data.c          Vtx/Gfx/Rig/Demo/ObjectData BSS storage
  * src/sssvnx_*_data.c etc.           overlay2/Dan/standalone/glyph BSS storage
  * src/sssvnx_dan_ram.s               Dan scratch-bank section-relative aliases
  * assets/sssvnx_game_assets.c        image BSS storage (replaces .incbin .s)
  * assets/sssvnx_asset_table.c        descriptor + recipe tables
  * assets/sssvnx_asset_table.json     deterministic metadata for host/audits
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import struct
import sys
from pathlib import Path

_TOOLS = str(Path(__file__).resolve().parent)
if _TOOLS not in sys.path:
    sys.path.insert(0, _TOOLS)

import gen_dan_data as gdan  # noqa: E402
import gen_overlay2_data as gov  # noqa: E402
import gen_rom_segments as grs  # noqa: E402
import gen_standalone_data as gsa  # noqa: E402

K_RAW8 = 1
K_BE16 = 2
K_VTX = 3
K_GFX = 4
K_RIGKEYFRAME = 5
K_DEMOINPUT = 6
K_IMAGE_RAW = 7
K_IMAGE_RNC = 8
K_IMAGE_BIN = 9
K_ZERO = 10
K_TYPED = 11
K_OBJECTDATA = 12
K_RIGANIM = 13
K_IMAGE_GLYPH = 14

ELEM_KIND = {
    "u8": 1, "s16": 2, "u16": 3, "s32": 4, "f32": 5,
    "struct077": 6, "struct098": 7, "struct099": 8, "struct107": 9,
}
ELEM_SIZE = {
    "u8": 1, "s16": 2, "u16": 2, "s32": 4, "f32": 4,
    "struct077": 6, "struct098": 8, "struct099": 24, "struct107": 14,
}
GFX_EXPANSION = {
    "gsDPLoadTextureBlock": 7,
    "gsDPLoadTextureBlockS": 7,
    "gsDPLoadTextureBlock_4b": 7,
    "gsDPLoadTextureBlockS_4b": 7,
    "gsDPLoadTextureBlock_4bS": 7,
    "gsSPClipRatio": 4,
}
HOST_RIGANIM_BYTES = 8 + 10 * 16
HOST_OBJECTDATA_STRIDE = 0xB8
N64_OBJECTDATA_STRIDE = 0x9C
# Source initializer indices in objects_7B9BD0.c (behaviourFlags and shadow
# bitfield structs are flattened by brace elision, so callback is field 32):
OBJECTDATA_BINDING_FIELDS = (3, 4, 5, 10, 32)  # dl1, dl2, dl3, collision, callback


def fail(message):
    raise ValueError(message)


def sha256_hex(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def fnv1a(name: str) -> int:
    h = 2166136261
    for b in name.encode("ascii"):
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def split_top_level(text: str):
    """Split a C initializer body on commas at brace/paren depth zero."""
    parts = []
    depth = 0
    start = 0
    for i, ch in enumerate(text):
        if ch in "({[":
            depth += 1
        elif ch in ")}]":
            depth -= 1
            if depth < 0:
                fail("unbalanced initializer braces")
        elif ch == "," and depth == 0:
            parts.append(text[start:i])
            start = i + 1
    if depth != 0:
        fail("unterminated initializer braces")
    tail = text[start:]
    if tail.strip():
        parts.append(tail)
    return [p.strip() for p in parts if p.strip() != ""]


def find_matching_brace(text: str, open_index: int) -> int:
    depth = 0
    for i in range(open_index, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return i
    fail("unmatched brace in initializer")
    return -1


def preprocess_source_conditionals(text: str) -> str:
    """Resolve the two pinned source conditionals deterministically.

    AVOID_UB is defined by the native build (keep the then branch); BUGFIX is
    not defined (keep the else branch).  Directives must match the exact
    supported forms; compound conditions, #elif, stray #else/#endif and
    unknown directives fail closed.
    """
    out = []
    state = None
    for line in text.splitlines():
        stripped = line.strip()
        if re.fullmatch(r"#\s*ifdef\s+AVOID_UB", stripped) or            re.fullmatch(r"#\s*if\s+defined\s*\(\s*AVOID_UB\s*\)", stripped):
            if state is not None:
                fail("nested source conditional")
            state = "avoidub_then"
            continue
        if re.fullmatch(r"#\s*ifdef\s+BUGFIX", stripped) or            re.fullmatch(r"#\s*if\s+defined\s*\(\s*BUGFIX\s*\)", stripped):
            if state is not None:
                fail("nested source conditional")
            state = "bugfix_then"
            continue
        if stripped.startswith("#"):
            if re.fullmatch(r"#\s*else", stripped):
                if state in ("avoidub_then", "bugfix_then"):
                    state = "avoidub_else" if state == "avoidub_then" else "bugfix_else"
                    continue
                fail("unexpected #else in source conditional")
            if re.fullmatch(r"#\s*endif", stripped):
                if state is None:
                    fail("unexpected #endif in source conditional")
                state = None
                continue
            if re.match(r"#\s*(if|ifdef|ifndef|elif)\b", stripped):
                fail("unsupported source conditional: " + stripped)
            if re.match(r"#\s*(include|define|undef)\b", stripped):
                out.append(line)
                continue
            fail("unsupported preprocessor directive: " + stripped)
        if state in ("avoidub_else", "bugfix_then"):
            continue
        out.append(line)
    if state is not None:
        fail("unterminated source conditional")
    return "\n".join(out)


def preprocess_avoidub(body: str) -> str:
    if re.search(r"(?m)^\s*#", body):
        fail("unresolved preprocessor directive in Gfx initializer")
    return body


def count_gfx_entries(body: str) -> int:
    body = preprocess_avoidub(body)
    count = 0
    i = 0
    n = len(body)
    while i < n:
        ch = body[i]
        if ch.isalpha() or ch == "_":
            j = i + 1
            while j < n and (body[j].isalnum() or body[j] == "_"):
                j += 1
            token = body[i:j]
            k = j
            while k < n and body[k].isspace():
                k += 1
            if k < n and body[k] == "(":
                count += GFX_EXPANSION.get(token, 1)
                depth = 0
                while k < n:
                    if body[k] == "(":
                        depth += 1
                    elif body[k] == ")":
                        depth -= 1
                        if depth == 0:
                            break
                    k += 1
                if depth != 0:
                    fail("unterminated macro call in Gfx initializer")
                i = k + 1
                continue
            i = j
            continue
        i += 1
    if count <= 0:
        fail("Gfx initializer has no entries")
    return count


_INT_TOKEN_RE = re.compile(r"-?(?:0x[0-9A-Fa-f]+|\d+)[uUlL]*")


def parse_ints(text: str):
    return [gdan._parse_c_int(tok) for tok in _INT_TOKEN_RE.findall(text)]


_DEMO_ROW_RE = re.compile(
    r"\{\s*([A-Za-z_]\w*|-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*)\s*,\s*"
    r"([A-Za-z_]\w*|-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*)\s*,\s*"
    r"([A-Za-z_]\w*|-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*)\s*,\s*"
    r"([A-Za-z_]\w*|-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*)\s*\}")


def _demo_value(tok: str) -> int:
    # Button macros (A_BUTTON, B_BUTTON, ...) are source constants; only the
    # row count and layout matter here because canonical bytes come from ROM.
    if tok == "END_DEMO":
        return 0xFFFF
    if re.fullmatch(r"-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*", tok):
        return gdan._parse_c_int(tok)
    return 0


def parse_demo_rows(sym_name: str, body: str):
    rows = []
    for raw_row in split_top_level(body):
        row = raw_row.strip()
        if not (row.startswith("{") and row.endswith("}")):
            fail(f"{sym_name}: DemoInput row is not braced: {row[:32]}")
        fields = split_top_level(row[1:-1])
        if len(fields) != 4:
            fail(f"{sym_name}: DemoInput row has {len(fields)} fields")
        rows.append(tuple(fields))
    return rows


def parse_dims(dims: str):
    if not dims:
        return []
    return [int(x) for x in re.findall(r"\[\s*(\d+)\s*\]", dims)]


class DataSymbol:
    def __init__(self, name, kind, dims, count, rom_offset, size, file, body="",
                 binding_fields=None):
        self.name = name
        self.kind = kind
        self.dims = dims
        self.count = count
        self.rom_offset = rom_offset
        self.size = size
        self.file = file
        self.body = body
        self.binding_fields = binding_fields or {}
        self.host_bytes = None

    @property
    def host_size(self):
        return self.host_bytes if self.host_bytes is not None else self.size


def load_yaml_file_map(sssv: Path):
    top, _assets = grs.flatten(grs.parse_yaml(str(sssv / "sssv.us.yaml")))
    file_sub = {}
    inc_start = {}
    for seg in top:
        parent_vram = seg.get("vram")
        parent_start = seg.get("start")
        for sub in seg.get("subsegments", []):
            path = sub.get("path")
            if not isinstance(path, str):
                continue
            if path.startswith("data/inc/"):
                inc_start[os.path.basename(path)] = sub["start"]
            elif path.startswith("data/"):
                file_sub[path[len("data/"):] + ".c"] = {
                    "start": sub["start"], "vram": parent_vram,
                    "parent_start": parent_start,
                }
    return file_sub, inc_start


def load_symbol_addrs(sssv: Path):
    vram = {}
    rom = {}
    text = (sssv / "symbol_addrs.us.txt").read_text(encoding="utf-8", errors="replace")
    for line in text.splitlines():
        m = re.match(r"\s*([A-Za-z_]\w*)\s*=\s*(0x[0-9A-Fa-f]+)", line)
        if not m:
            continue
        name = m.group(1)
        vram[name] = int(m.group(2), 16)
        mr = re.search(r"rom:\s*(0x[0-9A-Fa-f]+)", line)
        if mr:
            rom[name] = int(mr.group(1), 16)
    return vram, rom


def parse_data_files(sssv: Path):
    """Parse top-level data declarations from all YAML-owned data/*.c files."""
    file_sub, inc_start = load_yaml_file_map(sssv)
    data_dir = sssv / "src.us" / "data"
    idents = {}
    pointer_arrays = {}
    for file_name in sorted(file_sub):
        path = data_dir / file_name
        if not path.is_file():
            fail("YAML data source missing: " + str(path))
        original = path.read_text(encoding="utf-8", errors="replace")
        text = strip_comments(preprocess_source_conditionals(original))
        # All source-level conditionals are resolved; #include markers inside
        # Vtx initializers are handled while scanning.
        scan = text
        keyword_re = re.compile(
            r"(?m)^(?:const[ \t]+)?(Vtx|Gfx|RigKeyframe|RigAnimation|DemoInput|ObjectData|u8|u16|s16)[ \t]+"
            r"([A-Za-z_]\w*)[ \t]*(\[[^\]]*\])?[ \t]*=[ \t]*\{")
        pos = 0
        while True:
            m = keyword_re.search(scan, pos)
            if not m:
                break
            kind, name, dims, = m.group(1), m.group(2), m.group(3) or ""
            is_const = m.group(0).lstrip().startswith("const")
            open_index = m.end() - 1
            close_index = find_matching_brace(scan, open_index)
            tail = scan[close_index + 1:]
            tm = re.match(r"\s*;", tail)
            if not tm:
                fail(f"{file_name}:{name}: initializer is not terminated by ';'")
            body = scan[open_index + 1:close_index]
            pos = close_index + 1
            if name in idents:
                fail(f"duplicate data symbol {name} in {file_name} and {idents[name].file}")
            if kind in ("Vtx", "Gfx"):
                fixed = parse_dims(dims)
                if fixed:
                    if len(fixed) != 1:
                        fail(f"{name}: multi-dimensional {kind}")
                    count = fixed[0]
                else:
                    inc = re.search(r'#include\s+"([^"]+)"', body)
                    if kind == "Vtx":
                        if inc:
                            inc_path = sssv / "src.us" / inc.group(1)
                            inc_text = inc_path.read_text(encoding="utf-8", errors="replace")
                            rows = [ln for ln in inc_text.splitlines()
                                    if ln.strip() and not ln.strip().startswith(("/*", "//"))]
                            if not rows or not all("{{" in ln for ln in rows):
                                fail(f"{name}: unexpected Vtx include layout")
                            count = len(rows)
                        else:
                            count = len(re.findall(r"\{\s*\{", body))
                            if count <= 0:
                                fail(f"{name}: empty inline Vtx initializer")
                    else:
                        if inc:
                            fail(f"{name}: Gfx include unexpectedly used")
                        count = count_gfx_entries(body)
                size = count * (16 if kind == "Vtx" else 8)
                sym = DataSymbol(name, kind, [count], count, None, size,
                                 file_name, body)
            elif kind == "RigKeyframe":
                count = len(parse_ints(body)) // 7
                if count <= 0:
                    fail(f"{name}: empty RigKeyframe array")
                sym = DataSymbol(name, kind, [count], count, None, count * 14,
                                 file_name, body)
            elif kind == "RigAnimation":
                tokens = re.findall(r"[A-Za-z_]\w*|-?(?:0[xX][0-9A-Fa-f]+|\d+)[uUlL]*", body)
                if len(tokens) != 1 + 2 * 10:
                    fail(f"{name}: expected leading field plus 10 track descriptor pairs")
                tracks = []
                leading = gdan._s16(gdan._parse_c_int(tokens[0]))
                for ti in range(10):
                    p = tokens[1 + 2 * ti]
                    c = gdan._parse_c_int(tokens[2 + 2 * ti])
                    if p in ("NULL", "0"):
                        if c != 0:
                            fail(f"{name}: NULL track with nonzero count")
                        tracks.append(None)
                    else:
                        if c < 0:
                            fail(f"{name}: negative track count")
                        vm = re.fullmatch(r"D_([0-9A-Fa-f]{8})_[0-9A-Fa-f]+", p)
                        if vm:
                            n64_ptr = int(vm.group(1), 16)
                        else:
                            fail(f"{name}: cannot resolve track pointer symbol {p}")
                        tracks.append((p, c, n64_ptr))
                sym = DataSymbol(name, kind, [], 1, None, HOST_RIGANIM_BYTES,
                                 file_name, body)
                sym.leading = leading
                sym.tracks = tracks
            elif kind == "DemoInput":
                rows = parse_demo_rows(sym_name=name, body=body)
                count = len(rows)
                if count <= 0:
                    fail(f"{name}: no DemoInput rows")
                sym = DataSymbol(name, kind, [count], count, None, count * 6,
                                 file_name, body)
            elif kind == "ObjectData":
                rows = split_top_level(body)
                if len(rows) != 247:
                    fail(f"{name}: expected 247 ObjectData rows, got {len(rows)}")
                bindings = []
                for ri, row in enumerate(rows):
                    row = row.strip()
                    if not (row.startswith("{") and row.endswith("}")):
                        fail(f"{name}: row {ri} is not a braced initializer")
                    fields = split_top_level(row[1:-1])
                    if len(fields) != 52:
                        fail(f"{name}: row {ri} has {len(fields)} fields, expected 52")
                    for fi in OBJECTDATA_BINDING_FIELDS:
                        tok = fields[fi].strip()
                        if tok in ("NULL", "0", "0x00000000", "(void*)0"):
                            continue
                        if not re.fullmatch(r"[A-Za-z_]\w*", tok):
                            fail(f"{name}: row {ri} field {fi} is not a symbol: {tok}")
                        bindings.append((ri, OBJECTDATA_BINDING_FIELDS.index(fi), tok))
                sym = DataSymbol(name, kind, [247], 247, None,
                                 247 * N64_OBJECTDATA_STRIDE, file_name, body,
                                 {fi: None for fi in OBJECTDATA_BINDING_FIELDS})
                sym.host_bytes = 247 * HOST_OBJECTDATA_STRIDE
                sym.bindings = bindings
            elif kind in ("u16", "s16"):
                fixed = parse_dims(dims)
                count = fixed[0] if fixed else len(parse_ints(body))
                if count <= 0:
                    fail(f"{name}: empty scalar array")
                sym = DataSymbol(name, kind, [count], count, None, count * 2,
                                 file_name, body)
            elif kind == "u8":
                fixed = parse_dims(dims)
                if fixed:
                    count = fixed[0]
                else:
                    count = len(parse_ints(body))
                if count <= 0:
                    fail(f"{name}: empty u8 array")
                sym = DataSymbol(name, kind, [count], count, None, count,
                                 file_name, body)
            else:
                fail("unhandled declaration kind " + kind)
            idents[name] = sym

        pointer_decls = list(re.finditer(
            r"(?m)^s16\s*\*\s*[A-Za-z_]\w*", scan))
        parsed_decls = list(re.finditer(
            r"(?m)^s16\s*\*\s*([A-Za-z_]\w*)\s*\[\s*(\d+)\s*\]\s*=\s*\{(.*?)\}\s*;",
            scan, re.S))
        if len(parsed_decls) != len(pointer_decls):
            fail(f"{file_name}: unparsed s16 pointer array declaration")
        for pa in parsed_decls:
            name = pa.group(1)
            count = int(pa.group(2))
            targets = [t.strip() for t in pa.group(3).split(",") if t.strip()]
            if len(targets) != count:
                fail(f"{name}: pointer array count mismatch")
            if name in idents or name in pointer_arrays:
                fail("duplicate pointer array " + name)
            pointer_arrays[name] = targets
    return idents, pointer_arrays, file_sub, inc_start


def resolve_data_offsets(sssv: Path, idents, file_sub, inc_start):
    sym_vram, sym_rom = load_symbol_addrs(sssv)
    resolved = {}
    # Direct sources first.
    for name, sym in idents.items():
        m = re.search(r"_([0-9A-Fa-f]{5,6})$", name)
        if m and sym.kind not in ("Vtx", "Gfx"):
            sym.rom_offset = int(m.group(1), 16)
            continue
        if m:
            resolved[name] = int(m.group(1), 16)
        elif name in sym_rom:
            resolved[name] = sym_rom[name]
        elif name in inc_start:
            resolved[name] = inc_start[name]
        elif name in sym_vram and sym.file in file_sub:
            sub = file_sub[sym.file]
            pv, ps = sub.get("vram"), sub.get("parent_start")
            if isinstance(pv, int) and isinstance(ps, int):
                sub_vram = pv + (sub["start"] - ps)
                resolved[name] = sub["start"] + (sym_vram[name] - sub_vram)
    # Fill remaining per-file contiguous Vtx/Gfx layout.
    by_file = {}
    for name, sym in idents.items():
        if sym.kind in ("Vtx", "Gfx"):
            by_file.setdefault(sym.file, []).append(sym)
    for file_name, syms in by_file.items():
        if file_name not in file_sub:
            continue
        rel = []
        cur = 0
        for i, sym in enumerate(syms):
            if i > 0:
                cur = (cur + 7) & ~7
            rel.append(cur)
            cur += sym.size
        known = [i for i, s in enumerate(syms) if s.name in resolved]
        if known:
            ai = known[0]
            base = resolved[syms[ai].name] - rel[ai]
            for i, sym in enumerate(syms):
                if sym.name in resolved and resolved[sym.name] != base + rel[i]:
                    fail(f"{file_name}: inconsistent known offsets around {sym.name}")
        else:
            base = file_sub[file_name]["start"]
        for i, sym in enumerate(syms):
            resolved[sym.name] = base + rel[i]
    for name, sym in idents.items():
        if sym.kind in ("Vtx", "Gfx"):
            sym.rom_offset = resolved[name]
    # Non-VG symbols must have direct suffix offsets.
    for name, sym in idents.items():
        if sym.kind not in ("Vtx", "Gfx"):
            if sym.rom_offset is None:
                fail(f"{name}: no ROM offset")
    return resolved


def validate_data_against_rom(rom: bytes, idents):
    """Cross-check parsed values against the ROM canonical bytes."""
    for name, sym in idents.items():
        off = sym.rom_offset
        if off is None or off < 0 or sym.size < 0 or off + sym.size > len(rom):
            fail(f"{name}: ROM range truncated")
        if sym.kind == "Vtx":
            if off + sym.size > len(rom):
                fail(f"{name}: Vtx ROM range truncated")
        elif sym.kind == "Gfx":
            if off + sym.size > len(rom):
                fail(f"{name}: Gfx ROM range truncated")
        elif sym.kind == "RigKeyframe":
            vals = parse_ints(sym.body)
            if len(vals) != sym.count * 7:
                fail(f"{name}: RigKeyframe token count mismatch")
            raw = rom[off:off + sym.size]
            if len(raw) != sym.size:
                fail(f"{name}: RigKeyframe ROM truncated")
            for i in range(sym.count):
                row = [gdan._s16(struct.unpack_from(">H", raw, i * 14 + 2 * j)[0])
                       for j in range(6)]
                row.append(struct.unpack_from(">H", raw, i * 14 + 12)[0])
                want = [gdan._s16(v) for v in vals[i * 7:i * 7 + 6]]
                want.append(vals[i * 7 + 6] & 0xFFFF)
                if row != want:
                    fail(f"{name}: RigKeyframe row {i} differs from ROM")
        elif sym.kind == "DemoInput":
            rows = parse_demo_rows(name, sym.body)
            if len(rows) != sym.count:
                fail(f"{name}: DemoInput row parse mismatch")
            if off + sym.size > len(rom):
                fail(f"{name}: DemoInput ROM range truncated")
        elif sym.kind in ("s16", "u16"):
            vals = parse_ints(sym.body)
            if len(vals) != sym.count:
                fail(f"{name}: scalar array token count mismatch")
            raw = rom[off:off + sym.size]
            if len(raw) != sym.size:
                fail(f"{name}: scalar array ROM truncated")
            for i, v in enumerate(vals):
                be = struct.unpack_from(">H", raw, i * 2)[0]
                if (v & 0xFFFF) != be:
                    fail(f"{name}: scalar element {i} differs from ROM")
        elif sym.kind == "u8":
            vals = parse_ints(sym.body)
            if len(vals) > sym.count:
                fail(f"{name}: u8 token count exceeds array size")
            raw = rom[off:off + sym.size]
            if len(raw) != sym.size:
                fail(f"{name}: u8 ROM truncated")
            # A shorter source initializer (e.g. the 1-byte segment-placement
            # filler D_803FDEC0_7D1AD0[5000]) is C-zero-filled; its canonical
            # bytes still come from the ROM segment.
            if len(vals) == sym.count and bytes(v & 0xFF for v in vals) != raw:
                fail(f"{name}: u8 contents differ from ROM")
        elif sym.kind == "RigAnimation":
            raw = rom[off:off + 84]
            if len(raw) != 84:
                fail(f"{name}: RigAnimation ROM truncated")
            if struct.unpack_from(">h", raw, 0)[0] != sym.leading:
                fail(f"{name}: RigAnimation leading value differs from ROM")
            for ti, tr in enumerate(sym.tracks):
                ptr, cnt, pad = struct.unpack_from(">IhH", raw, 4 + ti * 8)
                if tr is None:
                    if ptr != 0 or cnt != 0:
                        fail(f"{name}: null track disagrees with ROM")
                else:
                    if ptr != tr[2] or cnt != tr[1] or pad != 0:
                        fail(f"{name}: track {ti} disagrees with ROM")


def build_typed_recipes(el_kind, dims, elem_size, rom_offset):
    count = 1
    for d in dims:
        count *= d
    return {
        "rom_offset": rom_offset, "count": count,
        "elem_kind": ELEM_KIND[el_kind], "elem_size": elem_size,
        "size": count * elem_size,
    }


def _is_int(value):
    return isinstance(value, int) and not isinstance(value, bool)


def plan_image_banks(entries):
    """Plan contiguous BSS banks for image arrays in original layout order.

    The game accesses some image arrays through interior offsets
    (``img_D_0102F010 + slot * 0x800`` for wreck/Evo metal variants).  If each
    symbol becomes an independent C array, ``-fdata-sections`` plus linker
    section ordering can place them in any order, breaking those relative
    offsets.  Group images that are contiguous in both ROM gap layout and
    original VRAM into one backing bank and expose each original symbol as an
    alias at its exact VMA offset.  Entries without a fixed VMA, or runs that
    reuse a VMA from a different ROM region (overlay levels), stay separate.

    ``entries`` items contain symbol, capacity (slot bytes), bytes, rom_start
    and vma (int or None).  Raises ValueError on any inconsistent input.
    """
    banks = []
    current = None
    seen = set()
    for entry in entries:
        symbol = entry.get("symbol")
        if not isinstance(symbol, str) or not re.fullmatch(
                r"[A-Za-z_][A-Za-z0-9_]*", symbol):
            fail(f"unsafe image symbol {symbol!r}")
        if symbol in seen:
            fail(f"duplicate image symbol {symbol}")
        seen.add(symbol)
        capacity = entry.get("capacity")
        if not _is_int(capacity) or capacity <= 0:
            fail(f"{symbol}: invalid image slot capacity {capacity!r}")
        bytes_ = entry.get("bytes", capacity)
        if not _is_int(bytes_) or bytes_ < 0 or bytes_ > capacity:
            fail(f"{symbol}: image bytes {bytes_!r} outside slot "
                 f"capacity 0x{capacity:X}")
        rom_start = entry.get("rom_start")
        if not _is_int(rom_start) or rom_start < 0:
            fail(f"{symbol}: invalid image ROM start {rom_start!r}")
        vma = entry.get("vma")
        if vma is not None and (not _is_int(vma) or vma < 0):
            fail(f"{symbol}: invalid image VMA {vma!r}")

        if vma is None:
            current = None
            banks.append({
                "bank": f"sssvnx_image_bank_{len(banks) + 1:04d}",
                "size": capacity,
                "vma": None,
                "rom_start": rom_start,
                "members": [{
                    "symbol": symbol, "offset": 0,
                    "capacity": capacity, "vma": None,
                }],
            })
            continue

        if current is not None:
            prev = current["members"][-1]
            expected_offset = prev["offset"] + prev["capacity"]
            if (vma == current["vma"] + expected_offset and
                    rom_start == prev["rom_end"]):
                current["members"].append({
                    "symbol": symbol, "offset": expected_offset,
                    "capacity": capacity, "vma": vma,
                    "rom_end": rom_start + capacity,
                })
                current["size"] = expected_offset + capacity
                continue
        current = {
            "bank": f"sssvnx_image_bank_{len(banks) + 1:04d}",
            "size": capacity,
            "vma": vma,
            "rom_start": rom_start,
            "members": [{
                "symbol": symbol, "offset": 0,
                "capacity": capacity, "vma": vma,
                "rom_end": rom_start + capacity,
            }],
        }
        banks.append(current)
    validate_image_banks(banks)
    return banks


def validate_image_banks(banks):
    """Fail closed unless every bank member is non-overlapping and in bounds."""
    seen = set()
    for bank in banks:
        name = bank.get("bank")
        if not isinstance(name, str) or not re.fullmatch(
                r"[A-Za-z_][A-Za-z0-9_]*", name):
            fail(f"invalid image bank name {name!r}")
        size = bank.get("size")
        if not _is_int(size) or size <= 0:
            fail(f"{name}: invalid image bank size {size!r}")
        members = bank.get("members")
        if not isinstance(members, list) or not members:
            fail(f"{name}: image bank has no members")
        cursor = 0
        for member in members:
            symbol = member.get("symbol")
            if (not isinstance(symbol, str) or symbol in seen or
                    not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", symbol)):
                fail(f"{name}: invalid or duplicate member {symbol!r}")
            seen.add(symbol)
            offset = member.get("offset")
            capacity = member.get("capacity")
            if not _is_int(offset) or offset < 0:
                fail(f"{symbol}: invalid image bank offset {offset!r}")
            if not _is_int(capacity) or capacity <= 0:
                fail(f"{symbol}: invalid image bank capacity {capacity!r}")
            if offset < cursor:
                fail(f"{name}: member {symbol} overlaps the previous slot")
            if offset + capacity > size:
                fail(f"{name}: member {symbol} extends past bank end")
            cursor = offset + capacity
        if cursor != size:
            fail(f"{name}: image bank has trailing unassigned capacity")


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sssv", required=True)
    parser.add_argument("--rom", required=True)
    parser.add_argument("--stage", required=True,
                        help="build-owned game stage (contains src.us, src, rom, assets)")
    parser.add_argument("--table", required=True, help="rom_assets.json")
    parser.add_argument("--assets", required=True, help="assets.json")
    parser.add_argument("--groups", default="all")
    parser.add_argument("--overlay2-linked",
                        action=argparse.BooleanOptionalAction, default=True,
                        help="emit overlay-2/Dan/standalone/terminal assets (default: on)")
    args = parser.parse_args(argv)
    overlay2_linked = bool(args.overlay2_linked)

    sssv = Path(args.sssv)
    stage = Path(args.stage)
    src_dir = stage / "src"
    data_stage_dir = stage / "src.us" / "data"
    asset_dir = stage / "assets"
    pending_writes = {}

    rom_bytes = Path(args.rom).read_bytes()
    if len(rom_bytes) != 0x800000:
        fail("ROM size mismatch")
    table = json.loads(Path(args.table).read_text(encoding="utf-8"))
    rom_meta = table.get("rom")
    if not isinstance(rom_meta, dict) or "sha256" not in rom_meta:
        fail("rom_assets.json is missing verified ROM metadata")
    rom_digest = sha256_hex(rom_bytes)
    if str(rom_meta["sha256"]).upper() != rom_digest:
        fail("ROM SHA-256 disagrees with rom_assets.json")
    if "size" in rom_meta and int(rom_meta["size"]) != len(rom_bytes):
        fail("ROM size disagrees with rom_assets.json")
    assets_manifest = json.loads(Path(args.assets).read_text(encoding="utf-8"))

    idents, pointer_arrays, file_sub, inc_start = parse_data_files(sssv)
    resolved = resolve_data_offsets(sssv, idents, file_sub, inc_start)
    validate_data_against_rom(rom_bytes, idents)

    descriptors = []
    typed_recipes = []
    obj_bindings = []
    obj_recipes = []
    rig_recipes = []
    typed_aux = {}
    seen_names = set()
    externs = set()
    ov_counts = {"symbols": 0, "pads": 0}

    def add_desc(name, dest, capacity, rom_offset, size, aux, kind, flags=0):
        if name in seen_names:
            fail("duplicate asset descriptor name " + name)
        seen_names.add(name)
        if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
            fail("unsafe descriptor name " + name)
        externs.add(dest)
        descriptors.append({
            "name": name, "dest": dest, "capacity": capacity,
            "rom_offset": rom_offset, "size": size, "aux": aux,
            "kind": kind, "flags": flags,
        })
        return len(descriptors) - 1

    ZERO_VTX = {
        "D_04008280_107FD0", "D_040089E0_108630", "D_040089D0_108720",
    }
    AVOID_UB_GFX = {"D_04000EF0_F1F50"}

    # ------------------------------------------------------------------
    # 636 data/*.c symbols -> BSS skeleton + descriptors
    # ------------------------------------------------------------------
    skeleton = [
        "/* Generated by gen_runtime_assets.py. Do not edit. */",
        "/* Payload-free BSS storage for data/*.c symbols; bytes come from ROM. */",
        "#include <stdint.h>",
        "#include <ultra64.h>",
        '#include "structs.h"',
        "",
        f"/* host RigAnimation storage bytes: {HOST_RIGANIM_BYTES} */",
        f"#define SSSVNX_RIGANIM_STORAGE (({HOST_RIGANIM_BYTES} + sizeof(RigAnimation) - 1) / sizeof(RigAnimation))",
        "",
    ]
    for name in sorted(idents):
        sym = idents[name]
        if sym.kind == "Vtx":
            if name in ZERO_VTX:
                add_desc(name, name, sym.size, 0, 0, 0, K_ZERO)
            else:
                add_desc(name, name, sym.size, sym.rom_offset, sym.size, 0, K_VTX)
            skeleton.append(f"Vtx {name}[{sym.count}];")
        elif sym.kind == "Gfx":
            flags = 1 if name in AVOID_UB_GFX else 0
            add_desc(name, name, sym.size, sym.rom_offset, sym.size, 0, K_GFX, flags)
            skeleton.append(f"Gfx {name}[{sym.count}];")
        elif sym.kind == "RigKeyframe":
            add_desc(name, name, sym.size, sym.rom_offset, sym.size, 0, K_RIGKEYFRAME)
            skeleton.append(f"RigKeyframe {name}[{sym.count}];")
        elif sym.kind == "DemoInput":
            add_desc(name, name, sym.size, sym.rom_offset, sym.size, 0, K_DEMOINPUT)
            skeleton.append(f"DemoInput {name}[{sym.count}];")
        elif sym.kind == "ObjectData":
            recipe_index = len(obj_recipes)
            for row, field, target in sym.bindings:
                externs.add(target)
                obj_bindings.append({
                    "row": row, "field": field, "host_ptr": target,
                })
            obj_recipes.append({
                "rom_offset": sym.rom_offset, "count": sym.count,
                "n64_stride": N64_OBJECTDATA_STRIDE,
                "binding_start": len(obj_bindings) - len(sym.bindings),
                "binding_count": len(sym.bindings),
            })
            add_desc(name, name, sym.host_size, sym.rom_offset, sym.size,
                     recipe_index, K_OBJECTDATA)
            skeleton.append(f"ObjectData {name}[{sym.count}];")
        elif sym.kind in ("u16", "s16"):
            add_desc(name, name, sym.size, sym.rom_offset, sym.size, 0, K_BE16)
            skeleton.append(f"{sym.kind} {name}[{sym.count}];")
        elif sym.kind == "u8":
            add_desc(name, name, sym.size, sym.rom_offset, sym.size, 0, K_RAW8)
            skeleton.append(f"u8 {name}[{sym.count}];")
        elif sym.kind == "RigAnimation":
            recipe_index = len(rig_recipes)
            arrays = []
            expected = []
            for tr in sym.tracks:
                if tr is None:
                    arrays.append(None)
                    expected.append(0)
                else:
                    arrays.append(tr[0])
                    expected.append(tr[2])
                    externs.add(tr[0])
            rig_recipes.append({
                "rom_offset": sym.rom_offset, "rig_symbol": name,
                "arrays": arrays, "expected_ptrs": expected,
            })
            add_desc(name, name, sym.host_size, sym.rom_offset, 84,
                     recipe_index, K_RIGANIM)
            skeleton.append(f"RigAnimation {name}[SSSVNX_RIGANIM_STORAGE];")
    skeleton.append("")
    for name, targets in sorted(pointer_arrays.items()):
        for t in targets:
            if t not in idents:
                fail(f"{name}: pointer target {t} missing")
            externs.add(t)
        skeleton.append(f"s16 *{name}[{len(targets)}] = {{")
        for t in targets:
            skeleton.append(f"    {t},")
        skeleton.append("};")
        skeleton.append("")
    pending_writes[src_dir / "sssvnx_runtime_data.c"] = (
        "\n".join(skeleton).rstrip() + "\n")

    # ------------------------------------------------------------------
    # Images -> BSS skeleton + descriptors
    # ------------------------------------------------------------------
    rom_asset_by_symbol = {}
    for row in table.get("assets", []):
        sym = row.get("image_symbol")
        if sym:
            rom_asset_by_symbol[sym] = row
    image_skeleton = [
        "/* Generated by gen_runtime_assets.py. Do not edit. */",
        "/* Payload-free BSS image storage; bytes come from ROM or O2R archive. */",
        "#include <stdint.h>",
        "",
    ]
    img_counts = {"raw": 0, "rnc": 0, "palette": 0, "bin": 0}
    image_entries = []
    for record in assets_manifest.get("assets", []):
        symbol = record["symbol"]
        if symbol not in rom_asset_by_symbol:
            fail("image asset missing from rom_assets.json: " + symbol)
        table_row = rom_asset_by_symbol[symbol]
        capacity = table_row["end"] - table_row["start"]
        if capacity <= 0:
            fail(f"{symbol}: empty ROM gap capacity")
        if record["rom_start"] != table_row["start"]:
            fail(f"{symbol}: image ROM start disagrees with rom_assets.json")
        rstart = int(record["rom_start"])
        rbytes = int(record["bytes"])
        if rstart < 0 or rbytes < 0 or rstart + rbytes > len(rom_bytes):
            fail(f"{symbol}: image ROM range truncated")
        if rbytes > capacity:
            fail(f"{symbol}: image bytes exceed ROM gap capacity")
        if "sha256" in record:
            if sha256_hex(rom_bytes[rstart:rstart + rbytes]) != str(record["sha256"]).upper():
                fail(f"{symbol}: image SHA-256 disagrees with ROM slice")
        kind_n = record["kind"]
        img_counts[kind_n] = img_counts.get(kind_n, 0) + 1
        if kind_n == "rnc":
            add_desc(symbol, symbol, capacity, record["rom_start"], 0, 0, K_IMAGE_RNC)
        elif kind_n == "bin":
            add_desc(symbol, symbol, record["bytes"], record["rom_start"],
                     record["bytes"], 0, K_IMAGE_BIN)
        elif kind_n in ("raw", "palette"):
            add_desc(symbol, symbol, record["bytes"], record["rom_start"],
                     record["bytes"], 0, K_IMAGE_RAW)
        else:
            fail(f"{symbol}: unknown image kind {kind_n}")
        image_entries.append({
            "symbol": symbol,
            "capacity": capacity,
            "bytes": rbytes,
            "rom_start": rstart,
            "vma": record.get("vma"),
        })
    image_banks = plan_image_banks(image_entries)
    for bank in image_banks:
        members = bank["members"]
        if len(members) == 1:
            member = members[0]
            image_skeleton.append(
                "__attribute__((used, aligned(16))) unsigned char "
                f"{member['symbol']}[{member['capacity']}];")
            continue
        bank_name = bank["bank"]
        image_skeleton.append(
            "/* Contiguous original image run; aliases keep relative slot "
            "addressing valid under linker section reordering. */")
        image_skeleton.append(
            "__attribute__((used, aligned(16))) unsigned char "
            f"{bank_name}[0x{bank['size']:X}];")
        asm = ["__asm__("]
        for member in members:
            sym = member["symbol"]
            asm.append(f'    ".globl {sym}\\n"')
            asm.append(
                f'    ".set {sym}, {bank_name} + 0x{member["offset"]:X}\\n"')
            asm.append(f'    ".type {sym}, %object\\n"')
            asm.append(f'    ".size {sym}, 0x{member["capacity"]:X}\\n"')
        asm.append(");")
        image_skeleton.extend(asm)
    pending_writes[asset_dir / "sssvnx_game_assets.c"] = (
        "\n".join(image_skeleton).rstrip() + "\n")

    if overlay2_linked:
        # ------------------------------------------------------------------
        # Overlay-2 typed data -> BSS skeleton + TYPED recipes
        # ------------------------------------------------------------------
        selected_groups = None
        group_spec = (args.groups or "all").strip()
        if group_spec not in ("", "all"):
            selected_groups = [g.strip() for g in group_spec.split(",") if g.strip()]
        ov_regions = gov.parse_regions(str(sssv), rom_bytes, table)
        ov_builder = gov.build_model(ov_regions)
        chunks = ov_builder.chunks
        aliases = ov_builder.aliases
        by_out_file = {}
        for chunk in chunks:
            by_out_file.setdefault(chunk["out_file"], []).append(chunk)
        for group in ("gorilla", "pose", "independent", "particles"):
            for out_file in gov.OUTPUT_FILES[group]:
                lines = [
                    "/* Generated by gen_runtime_assets.py. Do not edit. */",
                    "/* Payload-free BSS typed storage; bytes come from ROM. */",
                    "#include <stdint.h>",
                    "#include <ultra64.h>",
                    '#include "common.h"',
                    "",
                    "#if defined(__GNUC__)",
                    "#define SSSVNX_OVERLAY2_BSS(section_name, align) \\",
                    "    __attribute__((used, section(section_name), aligned(align)))",
                    "#else",
                    "#define SSSVNX_OVERLAY2_BSS(section_name, align)",
                    "#endif",
                    "",
                    '_Static_assert(sizeof(u8) == 1 && sizeof(s16) == 2 && sizeof(u16) == 2 && sizeof(s32) == 4 && sizeof(f32) == 4, "scalar sizes");',
                    '_Static_assert(sizeof(struct077) == 6, "struct077 size");',
                    '_Static_assert(sizeof(struct098) == 8, "struct098 size");',
                    '_Static_assert(sizeof(struct099) == 24, "struct099 size");',
                    "",
                ]
                if selected_groups is not None and group not in selected_groups:
                    lines.append(f"/* Batch {group} not selected in this build. */")
                else:
                    for chunk in by_out_file.get(out_file, []):
                        chunk_id = chunk["id"]
                        start, end = chunk["start"], chunk["end"]
                        region = chunk["region"]
                        region_def = gov.REGION_DEFS[region]
                        region_raw = ov_builder.raw(region)
                        section = f".bss.sssvnx_{chunk_id}"
                        section_macro = (
                            f"SSSVNX_OVERLAY2_SECTION_{chunk_id.upper().replace('-', '_')}")
                        lines.append(f"/* chunk {chunk_id}: source [0x{start:X},0x{end:X}) */")
                        lines.append(f'#define {section_macro} "{section}"')
                        lines.append("")
                        cursor = 0

                        def emit_pad(pad_start, pad_len):
                            pad = region_raw[pad_start:pad_start + pad_len]
                            pname = f"sssvnx_pad_{chunk_id}_{pad_start - start:04X}_{pad_len:04X}"
                            lines.append(f"SSSVNX_OVERLAY2_BSS({section_macro}, 1)")
                            lines.append(f"u8 {pname}[{pad_len}];")
                            lines.append("")
                            add_desc(pname, pname, pad_len,
                                     region_def["rom"] + pad_start, pad_len, 0, K_RAW8)
                            ov_counts["pads"] += 1

                        for spec in chunk["symbols"]:
                            rel = spec["source_offset"] - start
                            if rel < cursor:
                                fail(f"{chunk_id}: symbol {spec['name']} overlaps layout")
                            if rel > cursor:
                                emit_pad(start + cursor, rel - cursor)
                            cursor = rel
                            ctype = gov.CTYPES[spec["kind"]]
                            dims = "".join(f"[{d}]" for d in spec["dims"])
                            align = max(1, int(spec["alignment"]))
                            lines.append(f"SSSVNX_OVERLAY2_BSS({section_macro}, {align})")
                            lines.append(f"{ctype} {spec['name']}{dims};")
                            lines.append("")
                            el_kind = spec["kind"]
                            recipe = build_typed_recipes(
                                el_kind, spec["dims"], ELEM_SIZE[el_kind],
                                region_def["rom"] + spec["source_offset"])
                            if recipe["size"] != spec["size"]:
                                fail(f"{spec['name']}: typed recipe size disagrees with model")
                            recipe_index = len(typed_recipes)
                            typed_recipes.append(recipe)
                            add_desc(spec["name"], spec["name"], spec["size"],
                                     recipe["rom_offset"], recipe["size"],
                                     recipe_index, K_TYPED)
                            ov_counts["symbols"] += 1
                            cursor = rel + spec["size"]
                        total = end - start
                        if cursor < total:
                            emit_pad(start + cursor, total - cursor)
                            cursor = total
                        if cursor > total:
                            fail(f"{chunk_id}: emitted layout exceeds chunk")
                        lines.append("")
                    for alias in aliases:
                        if alias["out_file"] != out_file:
                            continue
                        lines.extend([
                            f"/* Verified alias {alias['name']} -> {alias['target']} + 0x{alias['delta']:X} */",
                            "__asm__(",
                            f'    ".globl {alias["name"]}\\n"',
                            f'    ".type {alias["name"]}, %object\\n"',
                            f'    ".size {alias["name"]}, {alias["size"]}\\n"',
                            f'    ".set {alias["name"]}, {alias["target"]} + 0x{alias["delta"]:X}\\n"',
                            ");",
                            "",
                        ])
                pending_writes[src_dir / out_file] = (
                    "\n".join(lines).rstrip() + "\n")

    if overlay2_linked:
        # ------------------------------------------------------------------
        # Standalone terminal scalars 7C79C0 + struct107[68] 7C6F90
        # ------------------------------------------------------------------
        term = gsa.SCHEMA_7C79C0
        term_raw = (sssv / "asm" / "data" / "7C79C0.data.s").read_text(encoding="utf-8")
        gsa.parse_asm(term_raw, term)
        term_lines = [
            "/* Generated by gen_runtime_assets.py. Do not edit. */",
            "#include <stdint.h>",
            "",
            "#if defined(__GNUC__)",
            "#define SSSVNX_BSS_SECTION(name) __attribute__((used, section(name), aligned(1)))",
            "#else",
            "#define SSSVNX_BSS_SECTION(name)",
            "#endif",
            "",
            '#define SSSVNX_TERMINAL_BSS ".bss.sssvnx_standalone_data_7C79C0"',
            "",
        ]
        cursor = 0
        for field in term["fields"]:
            off = field["offset"]
            if off > cursor:
                p_len = off - cursor
                pname = f"sssvnx_pad_{cursor:04X}"
                term_lines.append(f"SSSVNX_BSS_SECTION(SSSVNX_TERMINAL_BSS)")
                term_lines.append(f"uint8_t {pname}[{p_len}];")
                term_lines.append("")
                add_desc(pname, pname, p_len, term["rom_start"] + cursor, p_len,
                         0, K_RAW8)
            term_lines.append("SSSVNX_BSS_SECTION(SSSVNX_TERMINAL_BSS)")
            term_lines.append(f"{field['ctype']} {field['name']};")
            term_lines.append("")
            recipe_index = len(typed_recipes)
            typed_recipes.append({
                "rom_offset": term["rom_start"] + off,
                "count": 1, "elem_kind": ELEM_KIND[field["kind"]],
                "elem_size": field["size"], "size": field["size"],
            })
            add_desc(field["name"], field["name"], field["size"],
                     term["rom_start"] + off, field["size"], recipe_index, K_TYPED)
            field_end = off + field["size"]
            slot_end = off + field.get("slot_size", field["size"])
            if slot_end > field_end:
                p_len = slot_end - field_end
                pname = f"sssvnx_pad_{field_end:04X}"
                term_lines.append("SSSVNX_BSS_SECTION(SSSVNX_TERMINAL_BSS)")
                term_lines.append(f"uint8_t {pname}[{p_len}];")
                term_lines.append("")
                add_desc(pname, pname, p_len, term["rom_start"] + field_end, p_len,
                         0, K_RAW8)
            cursor = slot_end
        end_pad = term["total_size"] - cursor
        if end_pad > 0:
            pname = f"sssvnx_pad_{cursor:04X}"
            term_lines.append("SSSVNX_BSS_SECTION(SSSVNX_TERMINAL_BSS)")
            term_lines.append(f"uint8_t {pname}[{end_pad}];")
            term_lines.append("")
            add_desc(pname, pname, end_pad, term["rom_start"] + cursor, end_pad,
                     0, K_RAW8)
        pending_writes[src_dir / "sssvnx_terminal_data_7C79C0.c"] = (
            "\n".join(term_lines).rstrip() + "\n")

        arr = gsa.SCHEMA_7C6F90
        arr_raw = (sssv / "asm" / "data" / "7C6F90.data.s").read_text(encoding="utf-8")
        gsa.parse_asm_array(arr_raw, arr)
        arr_lines = [
            "/* Generated by gen_runtime_assets.py. Do not edit. */",
            "#include <stdint.h>",
            "#include <ultra64.h>",
            '#include "common.h"',
            "",
            f'_Static_assert(sizeof({arr["array_ctype"]}) == {arr["stride"]}, "struct107 stride");',
            "",
            "#if defined(__GNUC__)",
            "#define SSSVNX_BSS_ALIGNED(name, align) __attribute__((used, section(name), aligned(align)))",
            "#else",
            "#define SSSVNX_BSS_ALIGNED(name, align)",
            "#endif",
            "",
            '#define SSSVNX_STANDALONE_BSS ".bss.sssvnx_standalone_array_7C6F90"',
            "",
            "SSSVNX_BSS_ALIGNED(SSSVNX_STANDALONE_BSS, 2)",
            f'{arr["array_ctype"]} {arr["label"]}[{arr["rows"]}];',
            "",
            "SSSVNX_BSS_ALIGNED(SSSVNX_STANDALONE_BSS, 1)",
            f'uint8_t sssvnx_standalone_{arr["rom_start"]:X}_remainder[0x{arr["remainder_bytes"]:X}];',
            "",
        ]
        recipe_index = len(typed_recipes)
        typed_recipes.append({
            "rom_offset": arr["rom_start"], "count": arr["rows"],
            "elem_kind": ELEM_KIND["struct107"], "elem_size": arr["stride"],
            "size": arr["array_bytes"],
        })
        add_desc(arr["label"], arr["label"], arr["array_bytes"], arr["rom_start"],
                 arr["array_bytes"], recipe_index, K_TYPED)
        rem_name = f'sssvnx_standalone_{arr["rom_start"]:X}_remainder'
        add_desc(rem_name, rem_name, arr["remainder_bytes"],
                 arr["rom_start"] + arr["array_bytes"], arr["remainder_bytes"],
                 0, K_RAW8)
        pending_writes[src_dir / "sssvnx_standalone_data_7C6F90.c"] = (
            "\n".join(arr_lines).rstrip() + "\n")

    # ------------------------------------------------------------------
    # Glyph widths (0x2FA70, 400 bytes) -> BSS + descriptor
    # ------------------------------------------------------------------
    glyph_lines = [
        "/* Generated by gen_runtime_assets.py. Do not edit. */",
        "#include <stdint.h>",
        "",
        "uint8_t D_80154370[400];",
        "",
    ]
    add_desc("D_80154370", "D_80154370", 400, 0x2FA70, 400, 0, K_IMAGE_GLYPH)
    pending_writes[src_dir / "sssvnx_glyph_widths.c"] = "\n".join(glyph_lines)

    if overlay2_linked:
        # ------------------------------------------------------------------
        # Dan raw clips: keyframe BSS + RigAnimation recipes + ram aliases
        # ------------------------------------------------------------------
        dan_model = gdan.build_clips(str(sssv), args.rom, args.table)
        pending_writes[src_dir / "sssvnx_dan_ram.s"] = gdan.emit_dan_ram_s(dan_model)
        dan_lines = [
            "/* Generated by gen_runtime_assets.py. Do not edit. */",
            "/* Payload-free BSS for raw Dan clips; bytes come from ROM. */",
            "#include <stddef.h>",
            "#include <stdint.h>",
            "#include <ultra64.h>",
            '#include "common.h"',
            "",
            '_Static_assert(sizeof(RigKeyframe) == 14, "RigKeyframe size");',
            '_Static_assert(sizeof(BoneTrack) == 16, "BoneTrack size");',
            '_Static_assert(offsetof(RigAnimation, boneTrack) == 8, "RigAnimation boneTrack offset");',
            "",
            f"#define SSSVNX_RIGANIM_STORAGE (({HOST_RIGANIM_BYTES} + sizeof(RigAnimation) - 1) / sizeof(RigAnimation))",
            "",
        ]
        for clip in dan_model["clips"]:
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
                clip_arrays.append((name, track))
            for name, track in clip_arrays:
                count = track["count"]
                dan_lines.append(f"RigKeyframe {name}[{count}];")
                add_desc(name, name, count * 14,
                         clip["rom_start"] + track["offset"], count * 14,
                         0, K_RIGKEYFRAME)
            rig_symbol = clip["rig_symbol"]
            recipe_index = len(rig_recipes)
            arrays = []
            expected = []
            for track in clip["tracks"]:
                count = track["count"]
                if count == 0:
                    arrays.append(None)
                    expected.append(0)
                else:
                    aname = range_names[(track["offset"], count)]
                    externs.add(aname)
                    arrays.append(aname)
                    expected.append(track["pointer"])
            rig_recipes.append({
                "rom_offset": clip["rig_rom"], "rig_symbol": rig_symbol,
                "arrays": arrays, "expected_ptrs": expected,
            })
            add_desc(rig_symbol, rig_symbol, HOST_RIGANIM_BYTES,
                     clip["rig_rom"], 84, recipe_index, K_RIGANIM)
            dan_lines.append(f"RigAnimation {rig_symbol}[SSSVNX_RIGANIM_STORAGE];")
            dan_lines.append("")
        pending_writes[src_dir / "sssvnx_dan_data.c"] = (
            "\n".join(dan_lines).rstrip() + "\n")

    # ------------------------------------------------------------------
    # Descriptor / recipe table C
    # ------------------------------------------------------------------
    for rec in descriptors:
        rec["name_hash"] = fnv1a(rec["name"])
    for i, rec in enumerate(descriptors):
        rec["id"] = i
    # Validate every ROM-backed descriptor range.
    for rec in descriptors:
        if rec["kind"] in (K_ZERO,):
            if rec["size"] != 0:
                fail(f"{rec['name']}: zero descriptor has nonzero size")
            continue
        if rec["rom_offset"] < 0 or rec["size"] < 0 or \
           rec["rom_offset"] + rec["size"] > len(rom_bytes):
            fail(f"{rec['name']}: descriptor ROM range truncated")
    table_lines = [
        "/* Generated by gen_runtime_assets.py. Do not edit. */",
        "/* Descriptor and recipe metadata only; no ROM payload bytes. */",
        "#include <stddef.h>",
        "#include <stdint.h>",
        '#include "sssvnx_assets.h"',
        "",
    ]
    for name in sorted(externs):
        table_lines.append(f"extern unsigned char {name}[];")
    table_lines.append("")
    if typed_recipes:
        table_lines.append("static const SssvnxTypedRecipe g_typed[] = {")
        for r in typed_recipes:
            table_lines.append(
                f"    {{ 0x{r['rom_offset']:X}u, 0x{r['count']:X}u, "
                f"{r['elem_kind']}u, 0x{r['elem_size']:X}u }},")
        table_lines.append("};")
        table_lines.append("")
    else:
        table_lines.append("static const SssvnxTypedRecipe g_typed[1] = {{0,0,0,0}};")
        table_lines.append("")
    if obj_bindings:
        table_lines.append("static const SssvnxObjectBinding g_obj_bindings[] = {")
        for b in obj_bindings:
            table_lines.append(
                f"    {{ {b['row']}, {b['field']}, 0, (const void*){b['host_ptr']} }},")
        table_lines.append("};")
        table_lines.append("")
    else:
        table_lines.append("static const SssvnxObjectBinding g_obj_bindings[1] = {{0,0,0,0}};")
        table_lines.append("")
    if obj_recipes:
        table_lines.append("static const SssvnxObjectDataRecipe g_obj_recipes[] = {")
        for r in obj_recipes:
            table_lines.append(
                f"    {{ 0x{r['rom_offset']:X}u, 0x{r['count']:X}u, "
                f"0x{r['n64_stride']:X}u, 0, &g_obj_bindings[{r['binding_start']}], "
                f"{r['binding_count']}u, 0 }},")
        table_lines.append("};")
        table_lines.append("")
    else:
        table_lines.append("static const SssvnxObjectDataRecipe g_obj_recipes[1] = {{0,0,0,0,0,0,0}};")
        table_lines.append("")
    table_lines.append("static const SssvnxRigAnimationRecipe g_rig_recipes[] = {")
    for r in rig_recipes:
        arrs = ", ".join("0" if a is None else f"(const void*){a}" for a in r["arrays"])
        ptrs = ", ".join(f"0x{p:X}u" for p in r["expected_ptrs"])
        table_lines.append(
            f"    {{ 0x{r['rom_offset']:X}u, 10u, {{ {arrs} }}, {{ {ptrs} }} }},")
    table_lines.append("};")
    table_lines.append("")
    table_lines.append("const SssvnxAssetRecipes g_sssvnx_asset_recipes = {")
    table_lines.append(f"    g_typed, {len(typed_recipes)}u,")
    table_lines.append(f"    g_obj_recipes, {len(obj_recipes)}u,")
    table_lines.append(f"    g_rig_recipes, {len(rig_recipes)}u,")
    table_lines.append("};")
    table_lines.append("")
    table_lines.append("const SssvnxAssetDescriptor g_sssvnx_assets[] = {")
    kind_names = {
        K_RAW8: "SSSVNX_AK_RAW8", K_BE16: "SSSVNX_AK_BE16",
        K_VTX: "SSSVNX_AK_VTX", K_GFX: "SSSVNX_AK_GFX",
        K_RIGKEYFRAME: "SSSVNX_AK_RIGKEYFRAME",
        K_DEMOINPUT: "SSSVNX_AK_DEMOINPUT",
        K_IMAGE_RAW: "SSSVNX_AK_IMAGE_RAW", K_IMAGE_RNC: "SSSVNX_AK_IMAGE_RNC",
        K_IMAGE_BIN: "SSSVNX_AK_IMAGE_BIN", K_ZERO: "SSSVNX_AK_ZERO",
        K_TYPED: "SSSVNX_AK_TYPED", K_OBJECTDATA: "SSSVNX_AK_OBJECTDATA",
        K_RIGANIM: "SSSVNX_AK_RIGANIM", K_IMAGE_GLYPH: "SSSVNX_AK_IMAGE_GLYPH",
    }
    for rec in descriptors:
        table_lines.append(
            f'    {{ "{rec["name"]}", {rec["id"]}u, 0x{rec["name_hash"]:08X}u, '
            f'(void*){rec["dest"]}, 0x{rec["capacity"]:X}u, '
            f'0x{rec["rom_offset"]:X}u, 0x{rec["size"]:X}u, {rec["aux"]}u, '
            f'{kind_names[rec["kind"]]}, {rec["flags"]}u }},')
    table_lines.append("};")
    table_lines.append("")
    table_lines.append(f"const uint32_t g_sssvnx_asset_count = {len(descriptors)}u;")
    table_lines.append("")
    pending_writes[asset_dir / "sssvnx_asset_table.c"] = "\n".join(table_lines)

    metadata = {
        "schema": 1,
        "rom_sha256": sha256_hex(rom_bytes),
        "count": len(descriptors),
        "image_banks": [
            {
                "bank": bank["bank"], "size": bank["size"],
                "members": [
                    {"symbol": m["symbol"], "offset": m["offset"],
                     "capacity": m["capacity"]} for m in bank["members"]
                ],
            }
            for bank in image_banks if len(bank["members"]) > 1
        ],
        "counts": {
            "data_symbols": len(idents),
            "pointer_arrays": len(pointer_arrays),
            "images": len(assets_manifest.get("assets", [])),
            "image_kinds": img_counts,
            "image_banks": sum(1 for bank in image_banks
                               if len(bank["members"]) > 1),
            "overlay2_symbols": ov_counts["symbols"],
            "overlay2_pads": ov_counts["pads"],
            "typed_recipes": len(typed_recipes),
            "object_bindings": len(obj_bindings),
            "rig_recipes": len(rig_recipes),
        },
        "total_capacity": sum(r["capacity"] for r in descriptors),
        "total_canonical_bytes": sum(r["size"] for r in descriptors),
        "descriptors": descriptors,
        "typed_recipes": typed_recipes,
        "object_recipes": obj_recipes,
        "object_bindings": obj_bindings,
        "rig_recipes": rig_recipes,
    }
    pending_writes[asset_dir / "sssvnx_asset_table.json"] = (
        json.dumps(metadata, indent=1, sort_keys=True) + "\n")

    # All validation completed; publish the generated outputs atomically per
    # file only after every descriptor/recipe has been checked.
    for directory in (src_dir, data_stage_dir, asset_dir):
        directory.mkdir(parents=True, exist_ok=True)
    for path, content in pending_writes.items():
        path.write_text(content, encoding="utf-8", newline="\n")

    print("SSSV_NATIVE_RUNTIME_ASSETS descriptors=%d typed=%d obj_bindings=%d "
          "rig_recipes=%d capacity=%d canonical=%d" %
          (len(descriptors), len(typed_recipes), len(obj_bindings),
           len(rig_recipes), metadata["total_capacity"],
           metadata["total_canonical_bytes"]))
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, IndexError, struct.error,
            gdan.DanLayoutError) as exc:
        print("gen_runtime_assets: " + str(exc), file=sys.stderr)
        raise SystemExit(1)
