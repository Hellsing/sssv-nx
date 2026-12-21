#!/usr/bin/env python3
"""Read-only NRO/ELF startup auditor for the sssv-nx native route.

Validates the exact loader contract used by nx-hbloader v2.4.5 and libnx
v4.12.0: NRO header/segments, asset tail, ELF load layout, MOD0 self-relative
fields, LNY0/LNY1 ranges, RELA/RELR relocation processing (including the
libnx RELR decoder), BSS/TLS containment, startup symbol bindings/providers,
and the critical C-runtime symbol-provider boundary.

It never modifies the artifacts it inspects and uses no third-party parsers.
"""

from __future__ import annotations

import argparse
import hashlib
import pathlib
import re
import struct
import sys
from typing import Any

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import audit_link  # noqa: E402

NRO_MAGIC = 0x304F524E  # "NRO0"
NRO_START_SIZE = 16
NRO_HEADER_SIZE = 112
NRO_HEADER_TOTAL = NRO_START_SIZE + NRO_HEADER_SIZE
ASSET_MAGIC = 0x54455341  # "ASET"
MOD0_MAGIC = 0x30444F4D
LNY0_MAGIC = 0x30594E4C
LNY1_MAGIC = 0x31594E4C
LNY2_MAGIC = 0x32594E4C
R_AARCH64_NONE = 0
R_AARCH64_RELATIVE = 1027
PAGE = 0x1000

ELF_MAGIC = b"\x7fELF"
ELFCLASS64 = 2
ELFDATA2LSB = 1
ET_DYN = 3
EM_AARCH64 = 183

RUNTIME_SYMBOLS = audit_link.RUNTIME_PROVIDER_SYMBOLS
STARTUP_SYMBOLS = (
    "_start", "__nx_mod0", "__nx_dynamic", "__libnx_init", "main",
    "__appInit", "__appExit", "userAppInit", "userAppExit", "__nx_win_init",
    "__bss_start__", "__bss_end__", "_DYNAMIC", "__init_array_start",
    "__init_array_end", "__stack_top",
)
CONTROL_FORBIDDEN_TOKENS = (
    "libultraship", "libsssvnx_game", "sssvnx_game", "sssvnx_rom_segments",
    "sssvnx_game_assets", "libsssvnx_libultra_compat", "libultra_rom",
    "libdeko3d", "deko3d", "libglad", "libsdl", "sdl", "sdl2", "libvulkan",
    "libnvk", "rt64", "librecomp", "ultramodern", "n64modernruntime",
    "libplume", "gliden64", "fast3d", "libfast3d", "mesa", "libmesa",
    "nir", "libnir", "uam", "libuam",
    "sssv-boot-diag", "sssv-diag", "/switch/sssv-game",
    "native-boot.log", "native-diag.log", "native-snapshot.log", "SSSV-SNAP",
)
FULL_NATIVE_FORBIDDEN_STRINGS = (
    (b"/switch/sssvnx-game", "full_native_old_path"),
    (b"sdmc:/switch/sssv/rom.z64", "full_native_old_path"),
    (b"sssvnx-native.nro", "full_native_old_nro"),
    (b"SSSVRecomp-NX", "full_native_old_brand"),
    (b"C:/Users/", "full_native_local_path"),
    (b"C:\\Users\\", "full_native_local_path"),
    (b"/Users/", "full_native_local_path"),
)
FULL_NATIVE_CANONICAL_PATH = b"/switch/sssv-game"
FULL_NATIVE_NACP_NAME = b"sssv-nx"
FULL_NATIVE_NACP_AUTHOR = b"Hellsing"
# Short identifiers need word boundaries; longer archive/string tokens are
# unambiguous substrings (e.g. libfast3d.a). bsdListen is not SDL.
BOUNDARY_CONTROL_TOKENS = frozenset((
    "deko3d", "sdl", "sdl2", "rt64", "plume", "nvk", "mesa", "nir", "uam",
    "sssv-diag",
))


def _err(errors: list[dict], code: str, detail: str) -> None:
    errors.append({"code": code, "detail": detail})


def _align_up(value: int, align: int = PAGE) -> int:
    return (value + align - 1) & ~(align - 1)


def _s32(value: int) -> int:
    return value - 0x100000000 if value & 0x80000000 else value


def parse_nro(data: bytes) -> dict[str, Any]:
    errors: list[dict] = []
    info: dict[str, Any] = {"errors": errors, "size": len(data)}
    if len(data) < NRO_HEADER_TOTAL:
        _err(errors, "nro_truncated_header",
             f"NRO file is {len(data)} bytes; need at least {NRO_HEADER_TOTAL}")
        return info
    branch_word, mod_offset = struct.unpack_from("<II", data, 0)
    magic, unk1, header_size, unk2 = struct.unpack_from("<IIII", data, 0x10)
    raw_segments = [struct.unpack_from("<II", data, 0x20 + i * 8) for i in range(3)]
    bss_size, unk3 = struct.unpack_from("<II", data, 0x38)
    build_id = data[0x40:0x60]
    padding = data[0x60:0x80]
    info.update({
        "branch_word": branch_word,
        "mod_offset": mod_offset,
        "magic": magic,
        "version_raw": unk1,
        "header_size": header_size,
        "header_unk2": unk2,
        "segments": [{"file_off": off, "size": size} for off, size in raw_segments],
        "bss_size": bss_size,
        "header_unk3": unk3,
        "build_id": build_id,
        "padding": padding,
    })

    if magic != NRO_MAGIC or data[0x10:0x14] != b"NRO0":
        _err(errors, "nro_magic", f"expected NRO0 magic, got 0x{magic:08x}")
    if len(data) < header_size:
        _err(errors, "nro_truncated",
             f"file is {len(data)} bytes smaller than header->size {header_size}")
    if header_size < NRO_HEADER_TOTAL:
        _err(errors, "nro_header_size",
             f"header->size {header_size} smaller than header {NRO_HEADER_TOTAL}")
    if (branch_word >> 26) != 0b000101:
        _err(errors, "nro_start_branch",
             f"word0 0x{branch_word:08x} is not an AArch64 B instruction")
    imm26 = branch_word & 0x03FFFFFF
    if imm26 & 0x02000000:
        imm26 -= 0x04000000
    branch_target = imm26 * 4
    info["branch_target"] = branch_target
    if branch_target < NRO_HEADER_TOTAL or branch_target >= raw_segments[0][1]:
        _err(errors, "nro_start_branch",
             f"entry branch target 0x{branch_target:x} outside text segment")
    if mod_offset < NRO_HEADER_TOTAL or mod_offset % 4 != 0:
        _err(errors, "nro_mod_offset",
             f"NroStart.mod_offset 0x{mod_offset:x} invalid")

    segments = info["segments"]
    max_end = 0
    for i, seg in enumerate(segments):
        off, size = seg["file_off"], seg["size"]
        if off + size > 0xFFFFFFFF:
            _err(errors, "segment_overflow",
                 f"segment[{i}] off=0x{off:x}+size=0x{size:x} wraps u32")
        if off % PAGE or size % PAGE:
            _err(errors, "segment_alignment",
                 f"segment[{i}] off=0x{off:x} size=0x{size:x} not 0x1000 aligned")
        if off + size > header_size:
            _err(errors, "segment_out_of_bounds",
                 f"segment[{i}] end 0x{off+size:x} exceeds header->size 0x{header_size:x}")
        if i == 0 and (off != 0 or size == 0):
            _err(errors, "segment_text_offset",
                 f"text segment must start at 0 with nonzero size, got off=0x{off:x}")
        if i > 0:
            prev = segments[i - 1]
            prev_end = prev["file_off"] + prev["size"]
            if off < prev_end:
                _err(errors, "segment_overlap",
                     f"segment[{i}] off=0x{off:x} overlaps previous end 0x{prev_end:x}")
            elif off > prev_end:
                _err(errors, "segment_gap",
                     f"segment[{i}] off=0x{off:x} leaves gap after 0x{prev_end:x}")
        max_end = max(max_end, off + size)
    if header_size != max_end:
        _err(errors, "nro_size_inconsistent",
             f"header->size 0x{header_size:x} != last segment end 0x{max_end:x}")
    if header_size > 0xFFFFFFFF or bss_size > 0xFFFFFFFF or header_size + bss_size > 0xFFFFFFFF:
        _err(errors, "bss_overflow",
             f"header size 0x{header_size:x}+bss 0x{bss_size:x} wraps u32")
    mapped_total = _align_up(header_size + bss_size)
    data_off, data_size = segments[2]["file_off"], segments[2]["size"]
    rw_size = _align_up(data_size + bss_size)
    info["mapped_image_size"] = mapped_total
    info["rw_size"] = rw_size
    if data_off + rw_size != mapped_total:
        _err(errors, "bss_mapping_inconsistent",
             f"data.off 0x{data_off:x}+rw_size 0x{rw_size:x} != mapped 0x{mapped_total:x}")

    assets: list[dict] = []
    if header_size < len(data):
        tail = data[header_size:]
        if len(tail) < 8:
            _err(errors, "asset_truncated", "trailing bytes shorter than ASET header")
        else:
            amagic, aversion = struct.unpack_from("<II", tail, 0)
            if amagic != ASSET_MAGIC or tail[:4] != b"ASET":
                _err(errors, "asset_magic", f"expected ASET at 0x{header_size:x}, got {tail[:4]!r}")
            if aversion != 0:
                _err(errors, "asset_version", f"unsupported ASET version {aversion}")
            if len(tail) < 0x38:
                _err(errors, "asset_truncated", "trailing bytes shorter than NroAssetHeader")
            else:
                for i, name in enumerate(("icon", "nacp", "romfs")):
                    aoff, asz = struct.unpack_from("<QQ", tail, 8 + i * 16)
                    if aoff + asz > len(tail):
                        _err(errors, "asset_out_of_bounds",
                             f"{name} off=0x{aoff:x}+size=0x{asz:x} exceeds tail 0x{len(tail):x}")
                    assets.append({"name": name, "offset": aoff, "size": asz})
    info["assets"] = assets
    return info


def parse_elf(data: bytes) -> dict[str, Any]:
    errors: list[dict] = []
    info: dict[str, Any] = {"errors": errors, "size": len(data)}
    if len(data) < 64 or data[:4] != ELF_MAGIC:
        _err(errors, "elf_truncated_header", "missing ELF header")
        return info
    if data[4] != ELFCLASS64 or data[5] != ELFDATA2LSB or data[6] != 1:
        _err(errors, "elf_header", "expected ELF64 little-endian version 1")
    e_type, e_machine = struct.unpack_from("<HH", data, 16)
    if e_type != ET_DYN or e_machine != EM_AARCH64:
        _err(errors, "elf_machine", f"expected DYN/AArch64, got type={e_type} machine={e_machine}")
    (e_entry, e_phoff, e_shoff, e_flags, e_ehsize, e_phentsize, e_phnum,
     e_shentsize, e_shnum, e_shstrndx) = struct.unpack_from("<QQQIHHHHHH", data, 24)
    if e_phentsize != 56 or e_shentsize != 64:
        _err(errors, "elf_header", "unexpected program/section header entry size")
    if e_phoff + e_phnum * e_phentsize > len(data) or e_shoff + e_shnum * e_shentsize > len(data):
        _err(errors, "elf_truncated_header", "program or section header table out of file")
        return info
    phdrs = []
    for i in range(e_phnum):
        off = e_phoff + i * 56
        p_type, p_flags, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align = \
            struct.unpack_from("<IIQQQQQQ", data, off)
        phdrs.append({"type": p_type, "flags": p_flags, "offset": p_offset,
                      "vaddr": p_vaddr, "filesz": p_filesz, "memsz": p_memsz,
                      "align": p_align})
        if p_type == 1 and (p_offset + p_filesz > len(data) or p_vaddr + p_memsz > 0xFFFFFFFF):
            _err(errors, "elf_segment_bounds", f"PT_LOAD[{i}] outside file or u32 image")
    loads = sorted([p for p in phdrs if p["type"] == 1], key=lambda p: p["vaddr"])
    if len(loads) != 3:
        _err(errors, "elf_load_count", f"expected 3 PT_LOAD segments, got {len(loads)}")
    rw_load = None
    for i, load in enumerate(loads):
        end = load["vaddr"] + load["memsz"]
        info.setdefault("loads", []).append(load)
        if i < len(loads) - 1 and end > loads[i + 1]["vaddr"]:
            _err(errors, "elf_segment_overlap", f"PT_LOAD[{i}] overlaps next segment")
        if load["flags"] & 2:
            rw_load = load
    info["entry"] = e_entry
    info["loads"] = loads
    info["rw_load"] = rw_load
    info["elf_end"] = max((l["vaddr"] + l["memsz"] for l in loads), default=0)
    info["mapped_image_size"] = _align_up(info["elf_end"]) if loads else 0
    if not rw_load:
        _err(errors, "elf_load_count", "no writable PT_LOAD segment")

    # Sections.
    shstr_off = e_shoff + e_shstrndx * e_shentsize
    if shstr_off + 64 > len(data):
        _err(errors, "elf_section_table", "missing shstrtab header")
        return info
    sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size, sh_link, sh_info, sh_align, sh_entsize = \
        struct.unpack_from("<IIQQQQIIQQ", data, shstr_off)
    if sh_offset + sh_size > len(data):
        _err(errors, "elf_section_table", "shstrtab out of file")
        return info
    shstr = data[sh_offset:sh_offset + sh_size]
    sections: dict[str, dict] = {}
    raw_sections = []
    for i in range(e_shnum):
        off = e_shoff + i * 64
        (name_off, s_type, s_flags, s_addr, s_offset, s_size, s_link, s_info,
         s_align, s_entsize) = struct.unpack_from("<IIQQQQIIQQ", data, off)
        end = shstr.find(b"\0", name_off)
        name = shstr[name_off:end if end >= 0 else len(shstr)].decode("utf-8", "replace")
        sec = {"name": name, "type": s_type, "flags": s_flags, "addr": s_addr,
               "offset": s_offset, "size": s_size, "link": s_link,
               "info": s_info, "align": s_align, "entsize": s_entsize}
        raw_sections.append(sec)
        sections[name] = sec
        if s_type not in (8, 0) and s_offset + s_size > len(data):
            _err(errors, "elf_section_bounds", f"section {name} outside file")
    info["sections"] = sections
    info["raw_sections"] = raw_sections

    def vaddr_to_offset(addr: int) -> int | None:
        for load in loads:
            if load["vaddr"] <= addr < load["vaddr"] + load["filesz"]:
                return load["offset"] + (addr - load["vaddr"])
        return None

    info["vaddr_to_offset"] = vaddr_to_offset

    # Build ID note.
    note_sec = sections.get(".note.gnu.build-id")
    build_id_note = b""
    if note_sec and note_sec["size"] >= 16:
        note = data[note_sec["offset"]:note_sec["offset"] + note_sec["size"]]
        namesz, descsz, ntype = struct.unpack_from("<III", note, 0)
        desc_off = 12 + ((namesz + 3) & ~3)
        if namesz == 4 and ntype == 3 and desc_off + descsz <= len(note):
            build_id_note = note[desc_off:desc_off + descsz]
    info["build_id_note"] = build_id_note

    # Dynamic section.
    dyn_sec = sections.get(".dynamic")
    dynamic: dict[int, int] = {}
    dyn_addr = None
    dyn_bytes = b""
    if dyn_sec:
        dyn_addr = dyn_sec["addr"]
        dyn_bytes = data[dyn_sec["offset"]:dyn_sec["offset"] + dyn_sec["size"]]
    else:
        dyn_ph = next((p for p in phdrs if p["type"] == 2), None)
        if dyn_ph:
            dyn_addr = dyn_ph["vaddr"]
            dyn_bytes = data[dyn_ph["offset"]:dyn_ph["offset"] + dyn_ph["filesz"]]
    if not dyn_bytes:
        _err(errors, "elf_dynamic_missing", "no PT_DYNAMIC/.dynamic section")
    for i in range(0, len(dyn_bytes) - 15, 16):
        tag, val = struct.unpack_from("<QQ", dyn_bytes, i)
        if tag == 0:
            break
        dynamic.setdefault(tag, val)
    info["dynamic"] = dynamic
    info["dynamic_addr"] = dyn_addr
    if 1 in dynamic:
        _err(errors, "external_dynamic_dependency", "DT_NEEDED present in homebrew PIE")
    if 5 in dynamic and 6 in dynamic:
        # No dynamic symbol imports: all .dynsym entries must be null/section local.
        dynsym = sections.get(".dynsym")
        if dynsym and dynsym["size"] % 24 == 0:
            for i in range(dynsym["size"] // 24):
                st_name, st_info, st_other, st_shndx, st_value, st_size = \
                    struct.unpack_from("<IBBHQQ", data, dynsym["offset"] + i * 24)
                bind = st_info >> 4
                if st_shndx == 0 and st_name != 0 and bind != 0:
                    _err(errors, "external_dynamic_dependency",
                         f"undefined external dynsym entry at index {i}")

    # Symbols (static .symtab).
    symbols: dict[str, list[dict]] = {}
    symtab = sections.get(".symtab")
    strtab = sections.get(".strtab")
    if symtab and strtab and symtab["entsize"] in (0, 24) and symtab["size"] % 24 == 0:
        str_data = data[strtab["offset"]:strtab["offset"] + strtab["size"]]
        for i in range(symtab["size"] // 24):
            st_name, st_info, st_other, st_shndx, st_value, st_size = \
                struct.unpack_from("<IBBHQQ", data, symtab["offset"] + i * 24)
            end = str_data.find(b"\0", st_name)
            name = str_data[st_name:end if end >= 0 else len(str_data)].decode("utf-8", "replace")
            if not name:
                continue
            bind = st_info >> 4
            stype = st_info & 0xF
            sym = {"name": name, "bind": bind, "type": stype, "shndx": st_shndx,
                   "value": st_value, "size": st_size}
            symbols.setdefault(name, []).append(sym)
            if st_shndx == 0 and bind in (1, 2):
                _err(errors, "undefined_symbol", f"undefined global/weak symbol {name}")
    else:
        _err(errors, "elf_symbol_table", "missing .symtab/.strtab")
    info["symbols"] = symbols

    def get_symbol(name: str) -> dict | None:
        entries = symbols.get(name, [])
        for entry in entries:
            if entry["shndx"] != 0:
                return entry
        return entries[0] if entries else None

    info["get_symbol"] = get_symbol

    # MOD0.
    mod_sym = get_symbol("__nx_mod0")
    if not mod_sym:
        _err(errors, "mod0_missing_symbol", "__nx_mod0 symbol missing")
    else:
        mod_addr = mod_sym["value"]
        info["mod0_addr"] = mod_addr
        mod_off = vaddr_to_offset(mod_addr)
        if mod_off is None or mod_off + 0x34 > len(data):
            _err(errors, "mod0_out_of_range", f"__nx_mod0 0x{mod_addr:x} not file-backed")
        else:
            fields = struct.unpack_from("<7I", data, mod_off)
            magic_mod0 = fields[0]
            info["mod0"] = {
                "magic": magic_mod0,
                "dyn_offset": _s32(fields[1]),
                "bss_start_offset": _s32(fields[2]),
                "bss_end_offset": _s32(fields[3]),
                "eh_start_offset": _s32(fields[4]),
                "eh_end_offset": _s32(fields[5]),
                "unused": fields[6],
            }
            if magic_mod0 != MOD0_MAGIC:
                _err(errors, "mod0_magic", f"expected MOD0, got 0x{magic_mod0:08x}")
            dyn_resolved = mod_addr + _s32(fields[1])
            info["mod0"]["dynamic"] = dyn_resolved
            if dyn_resolved != dyn_addr:
                _err(errors, "mod0_dynamic",
                     f"MOD0 dynamic 0x{dyn_resolved:x} != .dynamic 0x{dyn_addr or 0:x}")
            if mod_addr + _s32(fields[1]) >= 0xFFFFFFFF:
                _err(errors, "mod0_dynamic", "MOD0 dynamic offset overflows image")
            bss_start = mod_addr + _s32(fields[2])
            bss_end = mod_addr + _s32(fields[3])
            info["mod0"]["bss_start"] = bss_start
            info["mod0"]["bss_end"] = bss_end
            if bss_start > bss_end or bss_start % 8 or bss_end % 8:
                _err(errors, "invalid_bss_range",
                     f"MOD0 BSS range [{bss_start:#x},{bss_end:#x}) invalid")
            if rw_load:
                rw_start = rw_load["vaddr"]
                rw_end = rw_load["vaddr"] + rw_load["memsz"]
                if bss_start < rw_start or bss_end > rw_end:
                    _err(errors, "invalid_bss_range",
                         f"MOD0 BSS [{bss_start:#x},{bss_end:#x}) outside RW segment "
                         f"[{rw_start:#x},{rw_end:#x})")
                if bss_end > info["mapped_image_size"]:
                    _err(errors, "invalid_bss_range", "MOD0 BSS end exceeds mapped image")
            bsym = get_symbol("__bss_start__")
            esym = get_symbol("__bss_end__")
            if bsym and bsym["value"] != bss_start:
                _err(errors, "mod0_bss_symbols",
                     f"__bss_start__ 0x{bsym['value']:x} != MOD0 0x{bss_start:x}")
            if esym and esym["value"] != bss_end:
                _err(errors, "mod0_bss_symbols",
                     f"__bss_end__ 0x{esym['value']:x} != MOD0 0x{bss_end:x}")
            if get_symbol("_DYNAMIC") and get_symbol("_DYNAMIC")["value"] != dyn_resolved:
                _err(errors, "mod0_dynamic",
                     f"_DYNAMIC 0x{get_symbol('_DYNAMIC')['value']:x} != MOD0 0x{dyn_resolved:x}")
            eh_start = mod_addr + _s32(fields[4])
            eh_end = mod_addr + _s32(fields[5])
            info["mod0"]["eh_start"] = eh_start
            info["mod0"]["eh_end"] = eh_end
            if eh_start > eh_end or eh_end > info["mapped_image_size"]:
                _err(errors, "mod0_eh_frame", f"invalid eh_frame range [{eh_start:#x},{eh_end:#x})")

            # LNY0/LNY1 extensions follow the 7 MOD0 words.
            ext_off = mod_off + 0x1C
            lny = {}
            if ext_off + 12 <= len(data):
                m0, gs, ge = struct.unpack_from("<Iii", data, ext_off)
                if m0 == LNY0_MAGIC:
                    lny["lny0"] = {"got_start": mod_addr + gs, "got_end": mod_addr + ge}
                    if mod_addr + gs > mod_addr + ge or mod_addr + ge > info["mapped_image_size"]:
                        _err(errors, "mod0_lny", "invalid LNY0 GOT range")
            if ext_off + 24 <= len(data):
                m1, rs, re_ = struct.unpack_from("<Iii", data, ext_off + 12)
                if m1 == LNY1_MAGIC:
                    lny["lny1"] = {"relro_start": mod_addr + rs, "relro_end": mod_addr + re_}
                    if mod_addr + rs > mod_addr + re_ or mod_addr + re_ > info["mapped_image_size"]:
                        _err(errors, "mod0_lny", "invalid LNY1 RELRO range")
            info["mod0"]["extensions"] = lny

    # Relocations: RELA and RELR from dynamic tags / sections.
    rela_addr = dynamic.get(7)
    relasz = dynamic.get(8, 0)
    relaent = dynamic.get(9, 24)
    rela_targets = []
    info["rela_count"] = relasz // 24 if relasz % 24 == 0 else 0
    info["rela_types"] = {}
    if relasz:
        info["rela_count"] = relasz // 24
        if relaent != 24 or relasz % 24 != 0:
            _err(errors, "invalid_rela", f"RELASZ {relasz} / RELAENT {relaent} malformed")
        elif rela_addr is None or rela_addr >= 0xFFFFFFFF:
            _err(errors, "invalid_rela", "DT_RELA missing")
        else:
            rela_off = vaddr_to_offset(rela_addr)
            if rela_off is None or rela_off + relasz > len(data):
                _err(errors, "invalid_rela", f"RELA 0x{rela_addr:x} not file-backed")
            else:
                for i in range(info["rela_count"]):
                    r_offset, r_info, r_addend = struct.unpack_from("<QQq", data, rela_off + i * 24)
                    rtype = r_info & 0xFFFFFFFF
                    info["rela_types"][rtype] = info["rela_types"].get(rtype, 0) + 1
                    if rtype == R_AARCH64_NONE:
                        continue
                    if rtype != R_AARCH64_RELATIVE:
                        _err(errors, "unsupported_relocation",
                             f"RELA[{i}] unsupported type {rtype}")
                        continue
                    if rw_load is None or not (rw_load["vaddr"] <= r_offset < rw_load["vaddr"] + rw_load["memsz"]) or r_offset % 8:
                        _err(errors, "relocation_target",
                             f"RELA[{i}] target 0x{r_offset:x} outside writable image or unaligned")
                    else:
                        rela_targets.append({"offset": r_offset, "addend": r_addend})
    info["rela_targets"] = rela_targets

    relr_addr = dynamic.get(0x24)
    relrsz = dynamic.get(0x23, 0)
    relrent = dynamic.get(0x25, 8)
    relr_targets: list[int] = []
    info["relr_entries"] = relrsz // 8 if relrsz % 8 == 0 else 0
    if relrsz:
        if relrent != 8 or relrsz % 8 != 0:
            _err(errors, "invalid_relr", f"RELRSZ {relrsz} / RELRENT {relrent} malformed")
        elif relr_addr is None or relr_addr >= 0xFFFFFFFF:
            _err(errors, "invalid_relr", "DT_RELR missing")
        else:
            relr_off = vaddr_to_offset(relr_addr)
            if relr_off is None or relr_off + relrsz > len(data):
                _err(errors, "invalid_relr", f"RELR 0x{relr_addr:x} not file-backed")
            else:
                entries = struct.unpack_from(f"<{relrsz // 8}Q", data, relr_off)
                ptr_valid = False
                ptr_base = 0
                for idx, entry in enumerate(entries):
                    if (entry & 1) == 0:
                        ptr_base = entry
                        ptr_valid = True
                        relr_targets.append(entry)
                    else:
                        if not ptr_valid:
                            _err(errors, "invalid_relr",
                                 f"RELR bitmap entry {idx} before any address entry")
                            break
                        bitmap = entry >> 1
                        # libnx's decoder: ptr[0] is the word right after the
                        # address/first bitmap slot; each bitmap covers 63 words
                        # immediately following the previous decoded range.
                        cursor = ptr_base + 8
                        while bitmap:
                            bit = (bitmap & -bitmap).bit_length() - 1
                            bitmap &= bitmap - 1
                            relr_targets.append(cursor + bit * 8)
                        ptr_base = cursor + 62 * 8
                # Validate every decoded target.
                if rw_load:
                    rw_start = rw_load["vaddr"]
                    rw_end = rw_load["vaddr"] + rw_load["memsz"]
                    file_end = rw_load["vaddr"] + rw_load["filesz"]
                    addends = []
                    for idx, target in enumerate(relr_targets):
                        if target % 8 or target < rw_start or target + 8 > rw_end:
                            _err(errors, "relocation_target",
                                 f"RELR target 0x{target:x} unaligned/outside RW segment")
                            continue
                        if target < file_end:
                            foff = vaddr_to_offset(target)
                            if foff is not None and foff + 8 <= len(data):
                                addend = struct.unpack_from("<Q", data, foff)[0]
                                addends.append(addend)
                    info["relr_addends"] = addends[:8]
    if relr_targets and len(set(relr_targets)) != len(relr_targets):
        _err(errors, "relocation_target", "duplicate RELR targets")
    info["relr_targets"] = relr_targets

    # Startup symbols.
    start = get_symbol("_start")
    if not start:
        _err(errors, "startup_symbol", "missing _start")
    elif start["value"] != e_entry:
        _err(errors, "startup_symbol", f"_start 0x{start['value']:x} != entry 0x{e_entry:x}")
    for name in ("__nx_dynamic", "__libnx_init", "main"):
        if not get_symbol(name):
            _err(errors, "startup_symbol", f"missing {name}")
    return info


def validate_cross(nro: dict, elf: dict, errors: list[dict]) -> None:
    if nro.get("errors") or elf.get("errors"):
        # Still cross-check when the fields exist.
        pass
    if not nro.get("segments") or not elf.get("loads"):
        return
    if nro.get("mod_offset") is not None and elf.get("mod0_addr") is not None:
        if nro["mod_offset"] != elf["mod0_addr"]:
            _err(errors, "mod0_offset_mismatch",
                 f"NRO mod_offset 0x{nro['mod_offset']:x} != ELF __nx_mod0 0x{elf['mod0_addr']:x}")
    note = elf.get("build_id_note") or b""
    if note:
        expected = (note + b"\0" * 32)[:32]
        if nro.get("build_id") != expected:
            _err(errors, "build_id_mismatch", "NRO build_id != padded ELF build-id note")
    loads = elf["loads"]
    if len(loads) == 3:
        for i, (seg, load) in enumerate(zip(nro["segments"], loads)):
            if load["vaddr"] % PAGE:
                _err(errors, "elf_segment_alignment",
                     f"ELF PT_LOAD[{i}] vaddr 0x{load['vaddr']:x} not page aligned")
            if seg["file_off"] != load["vaddr"]:
                _err(errors, "segment_layout_mismatch",
                     f"NRO segment[{i}] off 0x{seg['file_off']:x} != ELF vaddr 0x{load['vaddr']:x}")
            expected_size = _align_up(load["filesz"])
            if seg["size"] != expected_size:
                _err(errors, "segment_layout_mismatch",
                     f"NRO segment[{i}] size 0x{seg['size']:x} != ELF aligned filesz 0x{expected_size:x}")
    mapped = elf.get("mapped_image_size", 0)
    if nro.get("mapped_image_size") != mapped:
        _err(errors, "mapped_size_mismatch",
             f"NRO mapped 0x{nro.get('mapped_image_size',0):x} != ELF mapped 0x{mapped:x}")
    header_size = nro.get("header_size", 0)
    bss_size = nro.get("bss_size", 0)
    if mapped and header_size + bss_size != mapped:
        _err(errors, "bss_size_mismatch",
             f"NRO header 0x{header_size:x}+bss 0x{bss_size:x} != mapped 0x{mapped:x}")


def parse_map_providers(text: str, wanted: set[str]) -> dict[str, list[str]]:
    providers: dict[str, list[str]] = {}
    current_object: str | None = None
    section_re = re.compile(
        r"^\s*(?:\.[A-Za-z0-9_.$-]+\s+)?0x[0-9a-fA-F]+\s+0x[0-9a-fA-F]+\s+(.+)$"
    )
    symbol_re = re.compile(r"^\s*0x[0-9a-fA-F]+\s+([A-Za-z_][A-Za-z0-9_]*)\s*$")
    for line in text.splitlines():
        m = section_re.match(line)
        if m:
            tail = m.group(1).strip()
            if (".a(" in tail or ".o)" in tail or tail.endswith(".obj")
                    or tail.endswith(".o")):
                current_object = tail
            else:
                current_object = None
            continue
        m = symbol_re.match(line)
        if m and current_object and m.group(1) in wanted:
            providers.setdefault(m.group(1), [])
            if current_object not in providers[m.group(1)]:
                providers[m.group(1)].append(current_object)
    return providers


def _contains_identifier(text: str, token: str) -> bool:
    pattern = r"(?<![a-z0-9_])" + re.escape(token.lower()) + r"(?![a-z0-9_])"
    return re.search(pattern, text.lower()) is not None


def _cstring_field(blob: bytes, offset: int, length: int) -> bytes:
    field = blob[offset:offset + length]
    end = field.find(b"\0")
    return field if end < 0 else field[:end]


def parse_nacp_fields(blob: bytes) -> dict[str, Any]:
    """Return the fixed NACP identity fields and their raw field bounds."""
    if len(blob) < 0x3070:
        raise ValueError(f"NACP asset too small: {len(blob)} bytes")
    fields = {
        "name": _cstring_field(blob, 0x0, 0x200),
        "author": _cstring_field(blob, 0x200, 0x100),
        "version": _cstring_field(blob, 0x3060, 0x10),
    }
    result: dict[str, Any] = {
        "name": fields["name"].decode("utf-8", "replace"),
        "author": fields["author"].decode("utf-8", "replace"),
        "version": fields["version"].decode("utf-8", "replace"),
    }
    return result


def validate_nacp_caps(fields: dict[str, Any]) -> list[tuple[str, str]]:
    """Return (code, detail) errors for fixed-width NACP field violations."""
    errors: list[tuple[str, str]] = []
    raw_limits = (("name", 0x200), ("author", 0x100), ("version", 0x10))
    for key, limit in raw_limits:
        raw = fields.get(key)
        if not isinstance(raw, bytes):
            continue
        if len(raw) == 0:
            errors.append((f"full_native_nacp_{key}", f"NACP {key} is empty"))
        if len(raw) >= limit:
            errors.append((f"full_native_nacp_{key}_length",
                           f"NACP {key} is {len(raw)} bytes; field capacity is {limit - 1} bytes + NUL"))
    return errors


def _jpeg_sof_dims(data: bytes) -> tuple[int, int, int] | None:
    """Return (width, height, components) from the first JPEG SOF marker."""
    if len(data) < 4 or data[:2] != b"\xff\xd8":
        return None
    i = 2
    while i + 1 < len(data):
        if data[i] != 0xFF:
            i += 1
            continue
        marker = data[i + 1]
        i += 2
        if marker in (0xD8, 0xD9) or 0xD0 <= marker <= 0xD7:
            continue
        if i + 2 > len(data):
            return None
        length = struct.unpack_from(">H", data, i)[0]
        if length < 2 or i + length > len(data):
            return None
        if marker in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7,
                      0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
            if length < 8:
                return None
            _precision, height, width, components = struct.unpack_from(
                ">BHHB", data, i + 2)
            return width, height, components
        i += length
    return None


def _validate_full_native_identity(nro_data: bytes, elf_data: bytes, nro: dict,
                                   errors: list[dict],
                                   expect_nacp_version: str | None = None,
                                   expect_icon_bytes: bytes | None = None) -> dict[str, Any]:
    header_size = nro.get("header_size", 0)
    tail = nro_data[header_size:]
    assets = {a["name"]: a for a in nro.get("assets", [])}
    nacp_report: dict[str, Any] = {}

    for name, code in (("icon", "full_native_missing_icon"),
                       ("nacp", "full_native_missing_nacp")):
        asset = assets.get(name)
        if not asset or asset["size"] <= 0:
            _err(errors, code, f"NRO ASET {name} asset is missing or empty")
            continue
        blob = tail[asset["offset"]:asset["offset"] + asset["size"]]
        if name == "icon":
            dims = _jpeg_sof_dims(blob)
            if dims != (256, 256, 3):
                _err(errors, "full_native_icon_format",
                     f"icon must be a 256x256 3-component JPEG, got {dims}")
            elif expect_icon_bytes is not None and blob != expect_icon_bytes:
                _err(errors, "full_native_icon_identity",
                     "NRO icon bytes differ from the approved JPEG "
                     f"(embedded {len(blob)} B sha256 {hashlib.sha256(blob).hexdigest()}, "
                     f"expected {len(expect_icon_bytes)} B sha256 "
                     f"{hashlib.sha256(expect_icon_bytes).hexdigest()})")
        else:
            if len(blob) < 0x3070:
                _err(errors, "full_native_nacp_format",
                     f"NACP asset too small: {len(blob)} bytes")
            else:
                name_value = _cstring_field(blob, 0x0, 0x200)
                author_value = _cstring_field(blob, 0x200, 0x100)
                version_value = _cstring_field(blob, 0x3060, 0x10)
                parsed = {
                    "name": name_value,
                    "author": author_value,
                    "version": version_value,
                }
                nacp_report = {
                    k: v.decode("utf-8", "replace") for k, v in parsed.items()
                }
                for err_code, detail in validate_nacp_caps(parsed):
                    _err(errors, err_code, detail)
                if name_value != FULL_NATIVE_NACP_NAME:
                    _err(errors, "full_native_nacp_name",
                         f"NACP name is {name_value!r}, expected {FULL_NATIVE_NACP_NAME!r}")
                if author_value != FULL_NATIVE_NACP_AUTHOR:
                    _err(errors, "full_native_nacp_author",
                         f"NACP author is {author_value!r}, expected {FULL_NATIVE_NACP_AUTHOR!r}")
                if not version_value:
                    _err(errors, "full_native_nacp_version",
                         "NACP display version is empty")
                if expect_nacp_version is not None and version_value != expect_nacp_version.encode():
                    _err(errors, "full_native_nacp_version_mismatch",
                         f"NACP display version is {version_value!r}, expected {expect_nacp_version!r}")

    if FULL_NATIVE_CANONICAL_PATH not in nro_data:
        _err(errors, "full_native_canonical_path",
             f"NRO does not contain the canonical path {FULL_NATIVE_CANONICAL_PATH!r}")
    if FULL_NATIVE_CANONICAL_PATH not in elf_data:
        _err(errors, "full_native_canonical_path",
             f"ELF does not contain the canonical path {FULL_NATIVE_CANONICAL_PATH!r}")
    for token, code in FULL_NATIVE_FORBIDDEN_STRINGS:
        for blob_name, blob in (("nro", nro_data), ("elf", elf_data)):
            if token in blob:
                _err(errors, code,
                     f"{blob_name} contains forbidden legacy string {token!r}")
    return nacp_report


def validate_artifact(nro_path: pathlib.Path, elf_path: pathlib.Path,
                      map_path: pathlib.Path | None = None, *,
                      profile: str = "generic",
                      expect_build_id: str | None = None,
                      expect_nacp_version: str | None = None,
                      expect_icon: pathlib.Path | None = None) -> dict[str, Any]:
    errors: list[dict] = []
    warnings: list[dict] = []
    nro_data = nro_path.read_bytes()
    elf_data = elf_path.read_bytes()
    nro = parse_nro(nro_data)
    elf = parse_elf(elf_data)
    errors.extend(nro["errors"])
    errors.extend(elf["errors"])
    validate_cross(nro, elf, errors)

    map_text = ""
    if map_path is not None:
        map_text = map_path.read_text(encoding="utf-8", errors="replace")
    wanted = set(RUNTIME_SYMBOLS) | set(STARTUP_SYMBOLS) | {
        "sssvnx_game_strcmp", "sssvnx_game_strncpy", "sssvnx_game_strcpy",
        "sssvnx_game_strcat", "sssvnx_game_rand",
    }
    providers = parse_map_providers(map_text, wanted) if map_text else {}
    symbols = elf.get("symbols", {})

    # Runtime provider hygiene: no project/game archive may satisfy a C runtime
    # symbol (checked whenever map provenance is available).
    for name in sorted(RUNTIME_SYMBOLS):
        if name not in symbols:
            continue
        for provider in providers.get(name, []):
            if not audit_link.is_allowed_runtime_provider(provider):
                _err(errors, "runtime_provider_conflict",
                     f"{name} provided by {provider}")
    if map_path is not None:
        for name in sorted(RUNTIME_SYMBOLS):
            if name in symbols and not providers.get(name):
                _err(errors, "runtime_provider_missing",
                     f"{name} has no map provider attribution")

    if profile in ("control-c0", "full-native") and map_path is None:
        _err(errors, "map_required", f"profile {profile} requires --map")

    if profile == "control-c0":
        appinit = symbols.get("__appInit", [])
        defined = [s for s in appinit if s["shndx"] != 0]
        if not defined:
            _err(errors, "control_appinit", "libnx weak __appInit missing")
        else:
            for sym in defined:
                if sym["bind"] != 2:  # STB_WEAK
                    _err(errors, "control_appinit",
                         f"__appInit must remain libnx weak, got binding {sym['bind']}")
            for provider in providers.get("__appInit", []):
                if "libnx.a(" not in provider.replace("\\", "/").lower():
                    _err(errors, "control_appinit",
                         f"__appInit provider is not libnx: {provider}")
        for forbidden in ("userAppExit", "__nx_win_init"):
            if any(s["shndx"] != 0 and s["bind"] != 2 for s in symbols.get(forbidden, [])):
                _err(errors, "control_extra_hook", f"unexpected strong hook {forbidden}")
        lowered_map = map_text.replace("\\", "/").lower()
        for token in CONTROL_FORBIDDEN_TOKENS:
            if token in BOUNDARY_CONTROL_TOKENS:
                found = _contains_identifier(lowered_map, token)
            else:
                found = token.lower() in lowered_map
            if found:
                _err(errors, "control_forbidden_dependency", f"map contains {token}")
        for label in ("libultraship", "deko3d", "Fast3D", "SSSV-BOOT-DIAG",
                      "SSSV-DIAG", "SSSV-SNAP", "native-snapshot.log",
                      "/switch/sssv-game"):
            for blob_name, blob in (("nro", nro_data), ("elf", elf_data)):
                if label.encode() in blob:
                    _err(errors, "control_forbidden_string",
                         f"{blob_name} contains {label}")
        if expect_build_id:
            if expect_build_id.encode() not in nro_data:
                _err(errors, "control_build_id",
                     f"NRO missing build id {expect_build_id}")

    nacp_report: dict[str, Any] = {}
    if profile == "full-native":
        lowered_map = map_text.replace("\\", "/").lower()
        if "libsssvnx_game.a" not in lowered_map:
            _err(errors, "full_native_missing_game", "map lacks libsssvnx_game.a")
        if "libultraship" not in lowered_map:
            _err(errors, "full_native_missing_lus", "map lacks libultraship")
        expected_icon = expect_icon.read_bytes() if expect_icon is not None else None
        nacp_report = _validate_full_native_identity(
            nro_data, elf_data, nro, errors,
            expect_nacp_version=expect_nacp_version,
            expect_icon_bytes=expected_icon)
    elif expect_nacp_version is not None:
        _err(errors, "nacp_version_profile",
             "--expect-nacp-version requires --profile full-native")
    elif expect_icon is not None:
        _err(errors, "icon_identity_profile",
             "--expect-icon requires --profile full-native")

    if expect_build_id and profile != "control-c0":
        if expect_build_id.encode() not in nro_data:
            _err(errors, "build_id_missing", f"NRO missing build id {expect_build_id}")

    report = {
        "nro": {
            **{k: v for k, v in nro.items() if k not in ("errors", "padding", "build_id")},
            "build_id": nro.get("build_id", b"").hex(),
        },
        "elf": {
            "entry": elf.get("entry"),
            "elf_end": elf.get("elf_end"),
            "mapped_image_size": elf.get("mapped_image_size"),
            "mod0": elf.get("mod0"),
            "dynamic": {hex(k): hex(v) for k, v in elf.get("dynamic", {}).items()},
            "rela_count": elf.get("rela_count"),
            "rela_types": {hex(k): v for k, v in elf.get("rela_types", {}).items()},
            "relr_entries": elf.get("relr_entries"),
            "relr_target_count": len(elf.get("relr_targets", [])),
            "sections": {
                name: {"addr": s["addr"], "size": s["size"], "type": s["type"]}
                for name, s in elf.get("sections", {}).items()
                if name in (".text", ".rodata", ".data", ".bss", ".tdata", ".tbss",
                            ".main.tls", ".init_array", ".fini_array",
                            ".rela.dyn", ".relr.dyn", ".got", ".got.plt",
                            ".dynamic", ".eh_frame", ".gcc_except_table")
            },
            "startup": {
                name: [{"bind": s["bind"], "type": s["type"], "value": hex(s["value"])}
                       for s in symbols.get(name, []) if s["shndx"] != 0]
                for name in STARTUP_SYMBOLS if name in symbols
            },
            "runtime_providers": {
                name: providers.get(name, []) for name in sorted(RUNTIME_SYMBOLS)
                if name in providers
            },
        },
    }
    result = {
        "ok": not errors,
        "errors": errors,
        "warnings": warnings,
        "report": report,
        "nro_size": len(nro_data),
        "elf_size": len(elf_data),
        "profile": profile,
        "nacp": nacp_report,
    }
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--nro", required=True)
    parser.add_argument("--elf", required=True)
    parser.add_argument("--map")
    parser.add_argument("--profile", choices=("generic", "control-c0", "full-native"),
                        default="generic")
    parser.add_argument("--expect-build-id")
    parser.add_argument("--expect-nacp-version",
                        help="Require the full-native NACP display version to equal this value")
    parser.add_argument("--expect-icon",
                        help="Require the full-native ASET icon to match this JPEG byte-for-byte")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    result = validate_artifact(
        pathlib.Path(args.nro), pathlib.Path(args.elf),
        pathlib.Path(args.map) if args.map else None,
        profile=args.profile, expect_build_id=args.expect_build_id,
        expect_nacp_version=args.expect_nacp_version,
        expect_icon=pathlib.Path(args.expect_icon) if args.expect_icon else None)
    if args.json:
        import json
        print(json.dumps(result, indent=2, sort_keys=True))
    else:
        for err in result["errors"]:
            print(f"AUDIT violation={err['code']} detail={err['detail']}")
        for warning in result["warnings"]:
            print(f"AUDIT warning={warning['code']} detail={warning['detail']}")
        nro = result["report"]["nro"]
        elf = result["report"]["elf"]
        print(f"AUDIT profile={args.profile} result={'PASS' if result['ok'] else 'FAIL'} "
              f"errors={len(result['errors'])} nro_bytes={result['nro_size']} "
              f"mapped=0x{nro.get('mapped_image_size', 0):x} "
              f"rela={elf.get('rela_count')} relr_entries={elf.get('relr_entries')} "
              f"relr_targets={elf.get('relr_target_count')}")
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
