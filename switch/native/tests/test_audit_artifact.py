"""Self-contained tests for switch/native/tools/audit_artifact.py.

The fixture is a compact synthetic ELF/NRO pair with the same structural
invariants as a devkitA64-built libnx NRO (page-aligned segments, MOD0/LNY,
RELA/RELR, symbols and map providers). Every malformed case is derived from it
by a single mutation so each validation code is exercised in isolation.
"""

import pathlib
import struct
import sys
import tempfile
import unittest

TOOLS = pathlib.Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
import audit_artifact as audit  # noqa: E402
import audit_link  # noqa: E402

PAGE = 0x1000


def _align(value, align=PAGE):
    return (value + align - 1) & ~(align - 1)


def build_fixture():
    text = bytearray(0x2000)
    rodata = bytearray(0x1000)
    data = bytearray(0x1000)

    # _start: b 0x80 ; .word __nx_mod0-_start ; "HOMEBREW"
    struct.pack_into("<II", text, 0, 0x14000020, 0xF0)
    text[8:16] = b"HOMEBREW"

    mod0 = 0xF0
    # MOD0 fields are self-relative offsets.
    mod_fields = [
        audit.MOD0_MAGIC,
        0x3080 - mod0,  # dynamic
        0x4000 - mod0,  # bss start
        0x5000 - mod0,  # bss end
        0x2000 - mod0,  # eh_frame_hdr start == end
        0x2000 - mod0,
        0,
        audit.LNY0_MAGIC,
        0x3000 - mod0,
        0x3000 - mod0,
        audit.LNY1_MAGIC,
        0x3000 - mod0,
        0x3100 - mod0,
        audit.LNY2_MAGIC,
        1,
        0,
    ]
    struct.pack_into("<I", text, mod0, audit.MOD0_MAGIC)
    for i, value in enumerate(mod_fields[1:], start=1):
        struct.pack_into("<i", text, mod0 + i * 4, value)

    # One RELATIVE relocation + one RELR address/bitmap pair in rodata.
    struct.pack_into("<QQq", rodata, 0x00, 0x3010, audit.R_AARCH64_RELATIVE, 0x100)
    struct.pack_into("<QQ", rodata, 0x20, 0x3018, 1 | (1 << 3))  # bitmap bit 2 -> 0x3030
    struct.pack_into("<Q", data, 0x10, 0x100)   # RELA target initial
    struct.pack_into("<Q", data, 0x18, 0x100)   # RELR address target initial
    struct.pack_into("<Q", data, 0x30, 0x200)   # RELR bitmap target initial

    # Dynamic table at vaddr 0x3080 (data + 0x80).
    dyn_entries = [
        (7, 0x2000), (8, 24), (9, 24),
        (0x24, 0x2020), (0x23, 16), (0x25, 8),
        (0, 0),
    ]
    for i, (tag, val) in enumerate(dyn_entries):
        struct.pack_into("<QQ", data, 0x80 + i * 16, tag, val)

    # Build-id note at rodata vaddr 0x2080 (file offset 0x3080 in ELF).
    note_desc = bytes(range(20))
    note = struct.pack("<III", 4, 20, 3) + b"GNU\0" + note_desc
    rodata[0x80:0x80 + len(note)] = note
    nro_build_id = (note_desc + b"\0" * 32)[:32]

    # Section table layout.
    section_defs = [
        ("", 0, 0, 0, 0, 0, 0, 0, 0, 0),
        (".text", 1, 0, 0x0, 0x1000, 0x2000, 0, 0, 64, 0),
        (".rela.dyn", 4, 0x40, 0x2000, 0x3000, 24, 0, 0, 8, 24),
        (".relr.dyn", 19, 0x40, 0x2020, 0x3020, 16, 0, 0, 8, 8),
        (".note.gnu.build-id", 7, 0x2, 0x2080, 0x3080, len(note), 0, 0, 4, 0),
        (".data", 1, 0x3, 0x3000, 0x4000, 0x1000, 0, 0, 32, 0),
        (".dynamic", 6, 0x3, 0x3080, 0x4080, 0x70, 0, 0, 8, 16),
        (".bss", 8, 0x3, 0x4000, 0x5000, 0x1000, 0, 0, 32, 0),
    ]
    symtab_index = len(section_defs)
    strtab_index = symtab_index + 1
    shstrtab_index = symtab_index + 2

    strings = bytearray(b"\0")

    def add_string(name):
        offset = len(strings)
        strings.extend(name.encode() + b"\0")
        return offset

    symbols = []

    def add_symbol(name, value, bind, stype, shndx, size=0):
        symbols.append((add_string(name), bind << 4 | stype, 0, shndx, value, size))

    # index 0 null
    symbols.append((0, 0, 0, 0, 0, 0))
    add_symbol("_start", 0x0, 1, 2, 1, 0x80)
    add_symbol("__nx_mod0", 0xF0, 1, 0, 1)
    add_symbol("__nx_dynamic", 0x100, 1, 2, 1, 0x40)
    add_symbol("__libnx_init", 0x200, 2, 2, 1, 0x40)
    add_symbol("__appInit", 0x250, 2, 2, 1, 0x10)
    add_symbol("__appExit", 0x260, 2, 2, 1, 0x10)
    add_symbol("main", 0x300, 1, 2, 1, 0x100)
    add_symbol("memset", 0x180, 1, 2, 1, 0x20)
    add_symbol("strncpy", 0x190, 1, 2, 1, 0x20)
    add_symbol("__bss_start__", 0x4000, 1, 0, 7)
    add_symbol("__bss_end__", 0x5000, 1, 0, 7)
    add_symbol("_DYNAMIC", 0x3080, 1, 0, 6)

    symtab = b"".join(struct.pack("<IBBHQQ", *sym) for sym in symbols)
    strtab = bytes(strings)

    names = [entry[0] for entry in section_defs] + [".symtab", ".strtab", ".shstrtab"]
    shstr = bytearray(b"\0")
    name_offsets = []
    for name in names:
        name_offsets.append(len(shstr))
        shstr.extend(name.encode() + b"\0") if name else None

    symtab_off = 0x5000
    strtab_off = symtab_off + len(symtab)
    shstr_off = strtab_off + len(strtab)
    shoff = _align(shstr_off + len(shstr), 8)

    sections = list(section_defs)
    sections.append((".symtab", 2, 0, 0, symtab_off, len(symtab), strtab_index, 1, 8, 24))
    sections.append((".strtab", 3, 0, 0, strtab_off, len(strtab), 0, 0, 1, 0))
    sections.append((".shstrtab", 3, 0, 0, shstr_off, len(shstr), 0, 0, 1, 0))

    total_file = max(shoff + len(sections) * 64, 0x5000)
    elf = bytearray(total_file)
    ident = b"\x7fELF" + bytes([2, 1, 1, 0]) + b"\0" * 8
    struct.pack_into("<16sHHIQQQIHHHHHH", elf, 0, ident, 3, 183, 1, 0, 64, shoff,
                     0, 64, 56, 4, 64, len(sections), shstrtab_index)
    phdrs = [
        (1, 5, 0x1000, 0x0, 0x2000, 0x2000, 0x10000),
        (1, 4, 0x3000, 0x2000, 0x1000, 0x1000, 0x10000),
        (1, 6, 0x4000, 0x3000, 0x1000, 0x2000, 0x10000),
        (2, 6, 0x4080, 0x3080, 0x70, 0x70, 8),
    ]
    for i, (p_type, p_flags, p_off, p_vaddr, p_filesz, p_memsz, p_align) in enumerate(phdrs):
        struct.pack_into("<IIQQQQQQ", elf, 64 + i * 56, p_type, p_flags, p_off,
                         p_vaddr, p_vaddr, p_filesz, p_memsz, p_align)
    elf[0x1000:0x3000] = text
    elf[0x3000:0x4000] = rodata
    elf[0x4000:0x5000] = data
    elf[symtab_off:symtab_off + len(symtab)] = symtab
    elf[strtab_off:strtab_off + len(strtab)] = strtab
    elf[shstr_off:shstr_off + len(shstr)] = shstr
    for i, (sname, s_type, s_flags, s_addr, s_off, s_size, s_link, s_info,
             s_align, s_entsize) in enumerate(sections):
        struct.pack_into("<IIQQQQIIQQ", elf, shoff + i * 64,
                         name_offsets[i], s_type, s_flags, s_addr, s_off, s_size,
                         s_link, s_info, s_align, s_entsize)

    # NRO: copy the three page-aligned ELF segments, then overlay header.
    nro = bytearray()
    nro.extend(text)
    nro.extend(rodata)
    nro.extend(data)
    nro_header_size = len(nro)  # 0x4000
    nro[0:16] = struct.pack("<II", 0x14000020, 0xF0) + b"HOMEBREW"
    struct.pack_into("<IIII", nro, 0x10, audit.NRO_MAGIC, 0, nro_header_size, 0)
    struct.pack_into("<II", nro, 0x20, 0, 0x2000)
    struct.pack_into("<II", nro, 0x28, 0x2000, 0x1000)
    struct.pack_into("<II", nro, 0x30, 0x3000, 0x1000)
    struct.pack_into("<II", nro, 0x38, 0x1000, 0)
    nro[0x40:0x60] = nro_build_id
    asset = struct.pack("<II", audit.ASSET_MAGIC, 0) + b"\0" * (3 * 16)
    nro.extend(asset)

    map_text = "\n".join([
        " .text.memset   0x0000000000000180       0x20 C:/devkitPro/libc.a(libc_a-memset.o)",
        "                0x0000000000000180                memset",
        " .text.strncpy  0x0000000000000190       0x20 C:/devkitPro/libc.a(libc_a-strncpy.o)",
        "                0x0000000000000190                strncpy",
        " .text.__appInit 0x0000000000000250      0x10 C:/devkitPro/libnx/lib/libnx.a(init.o)",
        "                0x0000000000000250                __appInit",
        "",
    ])
    return bytes(elf), bytes(nro), map_text


class AuditArtifactTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.elf, cls.nro, cls.map_text = build_fixture()

    def run_validation(self, *, elf=None, nro=None, map_text=None, **kwargs):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            nro_path = root / "fixture.nro"
            elf_path = root / "fixture.elf"
            map_path = root / "fixture.map"
            nro_path.write_bytes(self.nro if nro is None else nro)
            elf_path.write_bytes(self.elf if elf is None else elf)
            map_path.write_text(self.map_text if map_text is None else map_text, encoding="utf-8")
            return audit.validate_artifact(nro_path, elf_path, map_path, **kwargs)

    def assert_error(self, result, code):
        self.assertFalse(result["ok"], result["errors"])
        codes = [e["code"] for e in result["errors"]]
        self.assertIn(code, codes, result["errors"])

    def test_valid_fixture_passes_generic_and_control(self):
        generic = self.run_validation()
        self.assertTrue(generic["ok"], generic["errors"])
        report = generic["report"]
        self.assertEqual(report["nro"]["magic"], audit.NRO_MAGIC)
        self.assertEqual(report["nro"]["mod_offset"], 0xF0)
        self.assertEqual(report["nro"]["mapped_image_size"], 0x5000)
        self.assertEqual(report["elf"]["rela_count"], 1)
        self.assertEqual(report["elf"]["rela_types"], {"0x403": 1})
        self.assertEqual(report["elf"]["relr_entries"], 2)
        self.assertEqual(report["elf"]["relr_target_count"], 2)
        control = self.run_validation(profile="control-c0")
        self.assertTrue(control["ok"], control["errors"])

    def test_invalid_magic(self):
        nro = bytearray(self.nro)
        nro[0x10:0x14] = b"XXXX"
        self.assert_error(self.run_validation(nro=bytes(nro)), "nro_magic")

    def test_truncated_nro_header(self):
        self.assert_error(self.run_validation(nro=self.nro[:64]), "nro_truncated_header")

    def test_truncated_elf_header(self):
        self.assert_error(self.run_validation(elf=self.elf[:32]), "elf_truncated_header")

    def test_out_of_bounds_segment(self):
        nro = bytearray(self.nro)
        struct.pack_into("<II", nro, 0x28, 0x2000, 0x400000)
        self.assert_error(self.run_validation(nro=bytes(nro)), "segment_out_of_bounds")

    def test_overlapping_segments(self):
        nro = bytearray(self.nro)
        struct.pack_into("<II", nro, 0x28, 0x1000, 0x1000)
        self.assert_error(self.run_validation(nro=bytes(nro)), "segment_overlap")

    def test_invalid_segment_alignment(self):
        nro = bytearray(self.nro)
        struct.pack_into("<II", nro, 0x28, 0x2100, 0x1000)
        self.assert_error(self.run_validation(nro=bytes(nro)), "segment_alignment")

    def test_overflowing_segment_end(self):
        nro = bytearray(self.nro)
        struct.pack_into("<II", nro, 0x30, 0xFFFFE000, 0x3000)
        result = self.run_validation(nro=bytes(nro))
        self.assertFalse(result["ok"])
        codes = [e["code"] for e in result["errors"]]
        self.assertTrue({"segment_overflow", "segment_out_of_bounds"} & set(codes), codes)

    def test_inconsistent_mod0_offset(self):
        nro = bytearray(self.nro)
        struct.pack_into("<I", nro, 4, 0xF4)
        self.assert_error(self.run_validation(nro=bytes(nro)), "mod0_offset_mismatch")

    def test_invalid_mod0_magic(self):
        elf = bytearray(self.elf)
        struct.pack_into("<I", elf, 0x1000 + 0xF0, 0x12345678)
        self.assert_error(self.run_validation(elf=bytes(elf)), "mod0_magic")

    def test_unsupported_relocation(self):
        elf = bytearray(self.elf)
        struct.pack_into("<Q", elf, 0x3000 + 8, 1025)  # bad r_info type
        self.assert_error(self.run_validation(elf=bytes(elf)), "unsupported_relocation")

    def test_relocation_target_outside_image(self):
        elf = bytearray(self.elf)
        struct.pack_into("<Q", elf, 0x3000, 0x9000)  # RELA r_offset outside RW
        self.assert_error(self.run_validation(elf=bytes(elf)), "relocation_target")
        elf2 = bytearray(self.elf)
        struct.pack_into("<Q", elf2, 0x3020, 0x9000)  # RELR target outside RW
        self.assert_error(self.run_validation(elf=bytes(elf2)), "relocation_target")

    def test_invalid_bss_range(self):
        elf = bytearray(self.elf)
        # bss_end_offset at MOD0 + 12: point before bss_start.
        struct.pack_into("<i", elf, 0x1000 + 0xF0 + 12, 0)
        self.assert_error(self.run_validation(elf=bytes(elf)), "invalid_bss_range")

    def test_truncated_asset_tail(self):
        nro = bytearray(self.nro[:0x4000 + 4])
        self.assert_error(self.run_validation(nro=bytes(nro)), "asset_truncated")

    def test_build_id_mismatch(self):
        nro = bytearray(self.nro)
        nro[0x40] ^= 0xFF
        self.assert_error(self.run_validation(nro=bytes(nro)), "build_id_mismatch")

    def test_runtime_provider_conflict_detected(self):
        bad_map = self.map_text.replace(
            "C:/devkitPro/libc.a(libc_a-strncpy.o)",
            "native/libsssvnx_game.a(string.c.obj)")
        result = self.run_validation(map_text=bad_map)
        self.assert_error(result, "runtime_provider_conflict")
        self.assertTrue(any("strncpy" in e["detail"] for e in result["errors"]))

    def test_control_profile_rejects_forbidden_dependency(self):
        bad_map = self.map_text + "\n .text 0x0 0x0 native/libsssvnx_game.a(string.c.obj)\n"
        self.assert_error(self.run_validation(map_text=bad_map, profile="control-c0"),
                          "control_forbidden_dependency")

    def test_control_profile_rejects_fast3d_mesa_and_sdl_archives(self):
        for token in ("native/libfast3d.a(x.o)", "native/libmesa.a(x.o)",
                      "native/libSDL2.a(x.o)", "native/libuam_private.a(uam_local.o)"):
            bad_map = self.map_text + f"\n .text 0x0 0x0 {token}\n"
            self.assert_error(
                self.run_validation(map_text=bad_map, profile="control-c0"),
                "control_forbidden_dependency")

    def test_control_profile_rejects_snapshot_tokens(self):
        for token in ("native-snapshot.log", "SSSV-SNAP"):
            self.assertIn(token, audit.CONTROL_FORBIDDEN_TOKENS)
            bad_map = self.map_text + (
                "\n .rodata 0x0 0x10 /switch/sssv-game/" + token + "\n")
            self.assert_error(
                self.run_validation(map_text=bad_map, profile="control-c0"),
                "control_forbidden_dependency")

    def full_fixture(self, *, name=b"sssv-nx", author=b"Hellsing",
                     version=b"0.1.0-m04a", icon_dims=(256, 256, 3),
                     icon_bytes=None, include_icon=True, include_nacp=True,
                     include_path=True, extra_nro=b"", extra_elf=b""):
        width, height, components = icon_dims
        body = (b"\x08" + struct.pack(">HHB", height, width, components)
                + bytes(range(1, 1 + components * 3)))
        if icon_bytes is not None:
            icon = icon_bytes if include_icon else b""
        else:
            icon = (b"\xff\xd8\xff\xc0" + struct.pack(">H", len(body) + 2) + body
                    + b"\xff\xd9") if include_icon else b""
        nacp = bytearray(0x4000)
        nacp[0:len(name)] = name
        nacp[0x200:0x200 + len(author)] = author
        nacp[0x3060:0x3060 + len(version)] = version
        nacp_bytes = bytes(nacp) if include_nacp else b""
        tail = (struct.pack("<II", audit.ASSET_MAGIC, 0)
                + struct.pack("<QQ", 0x38, len(icon))
                + struct.pack("<QQ", 0x38 + len(icon), len(nacp_bytes))
                + struct.pack("<QQ", 0, 0) + icon + nacp_bytes)
        nro = bytearray(self.nro[:0x4000])
        elf = bytearray(self.elf)
        if include_path:
            canonical = b"/switch/sssv-game/sssv-nx.nro\0"
            nro[0x3400:0x3400 + len(canonical)] = canonical
            elf[0x4400:0x4400 + len(canonical)] = canonical
        nro[0x3400 + 0x100:0x3400 + 0x100 + len(extra_nro)] = extra_nro
        elf[0x4400 + 0x100:0x4400 + 0x100 + len(extra_elf)] = extra_elf
        nro.extend(tail)
        map_text = self.map_text + (
            "\n .text 0x0 0x0 native/libsssvnx_game.a(x.o)"
            "\n .text 0x0 0x0 native/libultraship.a(x.o)\n")
        return bytes(elf), bytes(nro), map_text

    def run_full_validation(self, expect_nacp_version=None, expect_icon=None, **kwargs):
        elf, nro, map_text = self.full_fixture(**kwargs)
        return self.run_validation(elf=elf, nro=nro, map_text=map_text,
                                   profile="full-native",
                                   expect_nacp_version=expect_nacp_version,
                                   expect_icon=pathlib.Path(expect_icon) if expect_icon else None)

    def test_full_native_identity_icon_and_canonical_path(self):
        valid = self.run_full_validation()
        self.assertTrue(valid["ok"], valid["errors"])
        self.assertEqual(valid["nacp"],
                         {"name": "sssv-nx", "author": "Hellsing",
                          "version": "0.1.0-m04a"})
        expected = self.run_full_validation(expect_nacp_version="0.1.0-m04a")
        self.assertTrue(expected["ok"], expected["errors"])
        mismatch = self.run_full_validation(expect_nacp_version="0.1.0-preview.1")
        self.assert_error(mismatch, "full_native_nacp_version_mismatch")
        preview = self.run_full_validation(version=b"0.1.0-preview.1",
                                           expect_nacp_version="0.1.0-preview.1")
        self.assertTrue(preview["ok"], preview["errors"])
        too_long = self.run_full_validation(version=b"0123456789abcdef")
        self.assert_error(too_long, "full_native_nacp_version_length")
        cases = [
            (dict(include_icon=False), "full_native_missing_icon"),
            (dict(include_nacp=False), "full_native_missing_nacp"),
            (dict(icon_dims=(128, 128, 3)), "full_native_icon_format"),
            (dict(icon_dims=(256, 256, 4)), "full_native_icon_format"),
            (dict(name=b"SSSV-NX"), "full_native_nacp_name"),
            (dict(author=b"sssv-nx"), "full_native_nacp_author"),
            (dict(version=b""), "full_native_nacp_version"),
            (dict(version=b"0123456789abcdef"), "full_native_nacp_version_length"),
            (dict(name=b"x" * 512), "full_native_nacp_name_length"),
            (dict(author=b"y" * 256), "full_native_nacp_author_length"),
            (dict(include_path=False), "full_native_canonical_path"),
            (dict(extra_nro=b"/switch/sssvnx-game/native-diag.log"),
             "full_native_old_path"),
            (dict(extra_elf=b"/switch/sssvnx-game/native-boot.log"),
             "full_native_old_path"),
            (dict(extra_nro=b"sssvnx-native.nro"), "full_native_old_nro"),
            (dict(extra_elf=b"SSSVRecomp-NX"), "full_native_old_brand"),
            (dict(extra_nro=b"C:/Users/example/sssv"), "full_native_local_path"),
            (dict(extra_elf=b"C:\\Users\\example\\sssv"), "full_native_local_path"),
        ]
        for kwargs, code in cases:
            with self.subTest(code=code, kwargs=kwargs):
                result = self.run_full_validation(**kwargs)
                self.assert_error(result, code)

    def test_full_native_icon_identity_rejects_old_correctly_sized_jpeg(self):
        repo = pathlib.Path(__file__).resolve().parents[3]
        approved = repo / "assets" / "logo" / "sssv-nx-icon.jpg"
        source = repo / "assets" / "logo" / "sssv-nx-icon-source.jpg"
        self.assertTrue(approved.is_file())
        self.assertTrue(source.is_file())
        # The supplied source is another valid 256x256 3-component JPEG; the
        # retired procedural icon would fail this same byte-identity check.
        old_like = self.run_full_validation(
            icon_bytes=source.read_bytes(), expect_icon=approved)
        self.assert_error(old_like, "full_native_icon_identity")
        good = self.run_full_validation(
            icon_bytes=approved.read_bytes(), expect_icon=approved)
        self.assertTrue(good["ok"], good["errors"])

    def test_control_profile_requires_weak_libnx_appinit(self):
        elf = bytearray(self.elf)
        # Mutate __appInit binding GLOBAL in symtab. Find via symbol table offset:
        # fixture symtab starts at 0x5000; __appInit is index 5 (null + 4).
        symtab_off = 0x5000
        idx = 5
        st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from(
            "<IBBHQQ", elf, symtab_off + idx * 24)
        self.assertEqual(st_value, 0x250)
        struct.pack_into("<IBBHQQ", elf, symtab_off + idx * 24,
                         st_name, (1 << 4) | 2, st_other, st_shndx, st_value, st_size)
        self.assert_error(self.run_validation(elf=bytes(elf), profile="control-c0"),
                          "control_appinit")

    def test_control_profile_requires_expected_build_id_in_nro(self):
        self.assert_error(self.run_validation(profile="control-c0", expect_build_id="nope"),
                          "control_build_id")

    def test_audit_link_runtime_provider_gate(self):
        good = "\n".join([
            " .text.memset 0x0 0x20 C:/devkitPro/libc.a(libc_a-memset.o)",
            "                0x0000000000000000                memset",
            "",
        ])
        result, _, _, lines = audit_link.audit_map_text(good, "platform", "0")
        self.assertEqual(result, 0, lines)
        bad = "\n".join([
            " .text.strncpy 0x0 0x20 native/libsssvnx_game.a(string.c.obj)",
            "                0x0000000000000000                strncpy",
            "",
        ])
        result, _, _, lines = audit_link.audit_map_text(bad, "platform", "0")
        self.assertEqual(result, 1)
        self.assertTrue(any("strncpy" in line for line in lines), lines)
        spoof = "\n".join([
            " .text.strncpy 0x0 0x20 native/libc.a.backup/evil.a(o.o)",
            "                0x0000000000000000                strncpy",
            "",
        ])
        result, _, _, lines = audit_link.audit_map_text(spoof, "platform", "0")
        self.assertEqual(result, 1)
        # A project-side requester is not a provider; a reset output section
        # must not inherit stale object attribution.
        requester = "\n".join([
            "Archive member included to satisfy reference by file (symbol)",
            "native/libsssvnx_game.a(credits.c.obj)",
            " .text.out 0x0 0x10 *fill*",
            "                0x0000000000000000                strncpy",
            "",
        ])
        result, _, _, lines = audit_link.audit_map_text(requester, "platform", "0")
        self.assertEqual(result, 0, lines)
        self.assertEqual(audit.parse_map_providers(requester, {"strncpy"}), {})


if __name__ == "__main__":
    unittest.main(verbosity=1)
