"""Negative-control tests for the native audio provenance audit.

Every reintroduction path exercised here is synthetic and local: CMake glob or
source-list drift, pinned csplayer.c in staging, stale objects/dependencies,
archives, maps and ELF/NRO outputs, plus source-level proprietary/ROM-data
needles and repository binary artifacts. No ROM data is read or used.
"""

from __future__ import annotations

import importlib.util
import shutil
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
AUDIT_PATH = REPO / "switch" / "native" / "tools" / "audit_audio_provenance.py"
CLEAN_MARKER = b"SSSV_NATIVE_ALCSPLAYER_CLEANROOM_V1"


def make_nro(payload: bytes, magic: bytes = b"NRO0") -> bytes:
    return b"\x00" * 16 + magic + payload


def load_audit():
    spec = importlib.util.spec_from_file_location(
        "audit_audio_provenance", AUDIT_PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def make_ar(members: dict[str, bytes]) -> bytes:
    out = bytearray(b"!<arch>\n")

    def add(name: str, body: bytes) -> None:
        if len(name) > 15:
            name_bytes = name.encode("ascii")
            name_field = f"#1/{len(name_bytes)}".encode("ascii").ljust(16)
            payload = name_bytes + body
        else:
            name_field = (name + "/").ljust(16).encode("ascii")
            payload = body
        size = len(payload)
        header = (
            name_field +
            b"0".ljust(12) + b"0".ljust(6) + b"0".ljust(6) +
            b"100644".ljust(8) +
            str(size).encode("ascii").ljust(10) +
            b"`\n"
        )
        assert len(header) == 60, len(header)
        out.extend(header)
        out.extend(payload)
        if len(payload) & 1:
            out.extend(b"\n")

    for name, body in members.items():
        add(name, body)
    return bytes(out)


class AudioProvenanceTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.audit = load_audit()
        cls.cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8")

    # ---- source / CMake -------------------------------------------------
    def test_current_repo_sources_and_cmake_pass(self):
        src = self.audit.audit_sources(REPO)
        self.assertTrue(src["ok"], src["issues"])
        self.assertTrue(src["checks"]["clean_room_sources_no_proprietary"])
        self.assertIn("switch/native/src/audio_task.c",
                      src["remaining_open_scope_headers"])
        cm = self.audit.audit_cmake(self.cmake)
        self.assertTrue(cm["ok"], cm["issues"])
        self.assertTrue(cm["checks"]["recursive_glob_excludes_pinned_audio"])
        self.assertTrue(cm["checks"]["staged_path_excludes_pinned_audio"])
        self.assertTrue(cm["checks"]["staged_file_rejected"])
        self.assertTrue(cm["checks"]["no_forbidden_source_input"])
        self.assertTrue(cm["checks"]["audio_source_list_clean"])
        self.assertTrue(cm["checks"]["native_audio_sources_present"])

    def test_source_negative_controls_proprietary_rom_and_includes(self):
        rel = "switch/native/src/audio_al_csplayer.c"
        base = "/* SPDX-License-Identifier: MIT */\n#include <limits.h>\n"
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            p = root / rel
            p.parent.mkdir(parents=True)
            p.write_text(base, encoding="utf-8")
            (root / "switch" / "native" / "compat").mkdir(parents=True)
            # Provide a local header target for include-resolution tests.
            (root / "switch" / "native" / "src" / "local_ok.h").write_text(
                "/* project header */\n", encoding="utf-8")
            outside = root.parent / "session59_outside_header.h"
            outside.write_text("/* outside */\n", encoding="utf-8")
            self.assertEqual(
                self.audit.scan_source_file(p, rel, root), [])

            cases = [
                ("proprietary notice",
                 base + "/* Silicon Graphics proprietary */\n",
                 "proprietary notice marker"),
                ("rom magic bytes",
                 base.encode() + b"\x80\x37\x12\x40",
                 "embedded ROM header magic"),
                ("disallowed sdk include",
                 base + '#include <PR/libaudio.h>\n',
                 "disallowed SDK/data include"),
                ("pinned csplayer include",
                 base + '#include "../../libultra/audio/csplayer.c"\n',
                 "proprietary csplayer reference"),
                ("rom segment symbol",
                 base + "extern u8 _alSeqFileSegmentRomStart[];\n",
                 "ROM data/segment/include reference"),
                ("incbin data",
                 base + '.incbin "rom.bin"\n',
                 "ROM data/segment/include reference"),
                ("missing MIT SPDX",
                 "#include <limits.h>\n",
                 "missing SPDX-License-Identifier: MIT"),
                ("parent escape include",
                 base + '#include "../../../outside.h"\n',
                 "escaping/absolute include"),
                ("absolute include",
                 base + f'#include "{outside.as_posix()}"\n',
                 "escaping/absolute include"),
            ]
            for label, content, expected in cases:
                with self.subTest(label=label):
                    if isinstance(content, bytes):
                        p.write_bytes(content)
                    else:
                        p.write_text(content, encoding="utf-8")
                    issues = self.audit.scan_source_file(p, rel, root)
                    self.assertTrue(
                        any(expected in issue for issue in issues),
                        (label, issues))
            # A local project header containing a forbidden include is caught
            # recursively, and a symlinked escape is rejected when supported.
            p.write_text(base + '#include "local_ok.h"\n', encoding="utf-8")
            (root / "switch" / "native" / "src" / "local_ok.h").write_text(
                '#include <PR/libaudio.h>\n', encoding="utf-8")
            issues = self.audit.scan_source_file(p, rel, root)
            self.assertTrue(any("disallowed SDK/data include" in i
                                for i in issues), issues)
            try:
                (root / "switch" / "native" / "src" / "local_ok.h").unlink()
                (root / "switch" / "native" / "src" / "local_ok.h").symlink_to(
                    outside)
                p.write_text(base + '#include "local_ok.h"\n',
                             encoding="utf-8")
                issues = self.audit.scan_source_file(p, rel, root)
                self.assertTrue(any("include escapes project tree" in i
                                    for i in issues), issues)
            except (OSError, NotImplementedError):
                pass
            try:
                outside.unlink()
            except OSError:
                pass

    def test_repository_binary_artifact_negative_control(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            src = root / "switch" / "native"
            shutil.copytree(REPO / "switch" / "native" / "src", src / "src")
            shutil.copytree(REPO / "switch" / "native" / "compat",
                            src / "compat")
            (root / "tools").mkdir()
            (root / "docs").mkdir()
            ok = self.audit.audit_sources(root)
            self.assertTrue(ok["ok"], ok["issues"])
            (src / "capture.wav").write_bytes(b"RIFF....WAVE")
            bad = self.audit.audit_sources(root)
            self.assertFalse(bad["ok"])
            self.assertTrue(any("capture.wav" in i for i in bad["issues"]))
            (src / "capture.wav").unlink()
            (root / "assets").mkdir()
            (root / "assets" / "hidden.z64").write_bytes(b"\x80\x37\x12\x40")
            bad = self.audit.audit_sources(root)
            self.assertFalse(bad["ok"])
            self.assertTrue(any("hidden.z64" in i for i in bad["issues"]))

    def test_cmake_negative_controls(self):
        pin_exclude = (
            'list(FILTER SSSVNX_SSSV_ALL_SOURCES EXCLUDE REGEX '
            '"/src\\\\.us/libultra/audio/")')
        self.assertIn(pin_exclude, self.cmake)
        self.assertFalse(self.audit.audit_cmake(
            self.cmake.replace(pin_exclude, ""))["ok"])
        staged = (
            'list(FILTER SSSVNX_SSSV_ALL_SOURCES EXCLUDE REGEX\n'
            '        "${SSSVNX_GAME_STAGE_DIR}/src\\\\.us/libultra/audio/")')
        self.assertIn(staged, self.cmake)
        self.assertFalse(self.audit.audit_cmake(
            self.cmake.replace(staged, ""))["ok"])
        guard_start = self.cmake.index(
            'if(EXISTS "${SSSVNX_GAME_STAGE_DIR}/src.us/libultra/audio/'
            'csplayer.c")')
        guard_end = self.cmake.index("endif()", guard_start) + len("endif()")
        mutated = self.cmake[:guard_start] + self.cmake[guard_end:]
        self.assertFalse(self.audit.audit_cmake(mutated)["ok"])
        guard = self.cmake[guard_start:guard_end]
        weakened = self.cmake[:guard_start] + guard.replace(
            "message(FATAL_ERROR", "message(STATUS") + self.cmake[guard_end:]
        report = self.audit.audit_cmake(weakened)
        self.assertFalse(report["ok"])
        self.assertFalse(report["checks"]["staged_file_rejected"])
        mutated = self.cmake.replace(
            '    "${SSSVNX_SSSV_SRC}/src.us/core/audiomgr.c"\n)',
            '    "${SSSVNX_SSSV_SRC}/src.us/core/audiomgr.c"\n'
            '    "${SSSVNX_SSSV_SRC}/src.us/libultra/audio/csplayer.c"\n)')
        report = self.audit.audit_cmake(mutated)
        self.assertFalse(report["ok"])
        self.assertFalse(report["checks"]["audio_source_list_clean"])
        self.assertFalse(report["checks"]["no_forbidden_source_input"])
        mutated = self.cmake.replace(
            "        src/audio_al_csplayer.c\n", "")
        report = self.audit.audit_cmake(mutated)
        self.assertFalse(report["ok"])
        self.assertFalse(report["checks"]["native_audio_sources_present"])
        mutated = self.cmake.replace(
            "        src/audio_al_csplayer.c\n",
            "        src/audio_al_csplayer.c\n        src/audio_al_sneaky.c\n")
        report = self.audit.audit_cmake(mutated)
        self.assertFalse(report["ok"])
        self.assertFalse(report["checks"]["native_audio_sources_present"])
        # Comments mentioning the forbidden name must not trip the guard
        # scanner (comment stripping), while the actual guard remains.
        commented = self.cmake.replace(
            "        src/audio_al_core.c\n",
            "        # pinned csplayer.c must never be added here\n"
            "        src/audio_al_core.c\n")
        self.assertTrue(self.audit.audit_cmake(commented)["ok"])
        # Re-exposing the pinned audio internal-header include directory must
        # fail even without changing source lists.
        include_anchor = (
            '    "${SSSVNX_SSSV_SRC}/src.us/core"\n'
            ')')
        self.assertIn(include_anchor, self.cmake)
        includes_bad = self.cmake.replace(
            include_anchor,
            '    "${SSSVNX_SSSV_SRC}/src.us/core"\n'
            '    "${SSSVNX_SSSV_SRC}/src.us/libultra/audio"\n'
            ')', 1)
        report = self.audit.audit_cmake(includes_bad)
        self.assertFalse(report["ok"])
        self.assertFalse(report["checks"]["game_include_list_clean"])

    # ---- staging --------------------------------------------------------
    def test_stage_negative_controls(self):
        with tempfile.TemporaryDirectory() as td:
            stage = Path(td) / "stage"
            (stage / "src.us" / "core").mkdir(parents=True)
            (stage / "src.us" / "core" / "audiomgr.c").write_text(
                "/* game */\n", encoding="utf-8")
            (stage / "src.us" / "audio_al_csplayer.c").write_text(
                "/* project */\n", encoding="utf-8")
            self.assertTrue(self.audit.audit_stage(stage)["ok"])
            benign = stage / "src.us" / "core" / "pretty.c"
            benign.write_text("/* __CSPHandleMIDIMsg */\n", encoding="utf-8")
            report = self.audit.audit_stage(stage)
            self.assertFalse(report["ok"])
            self.assertTrue(any("legacy_proprietary_symbol" in i
                                for i in report["issues"]))
            benign.unlink()
            bad = stage / "src.us" / "libultra" / "audio"
            bad.mkdir(parents=True)
            (bad / "renamed.c").write_text(
                "/* Silicon Graphics unpublished proprietary */\n",
                encoding="utf-8")
            report = self.audit.audit_stage(stage)
            self.assertFalse(report["ok"])
            self.assertTrue(any("proprietary notice marker" in i
                                for i in report["issues"]))
            (bad / "renamed.c").unlink()
            (bad / "csplayer.c").write_text("/* pinned */\n", encoding="utf-8")
            report = self.audit.audit_stage(stage)
            self.assertFalse(report["ok"])
            self.assertTrue(any("csplayer.c" in i for i in report["issues"]))
            (bad / "csplayer.c").unlink()
            (bad / "my_csplayer.cpp").write_text("int x;\n", encoding="utf-8")
            report = self.audit.audit_stage(stage)
            self.assertFalse(report["ok"])
            self.assertTrue(any("my_csplayer.cpp" in i for i in report["issues"]))

    # ---- build dir / archives -------------------------------------------
    def _clean_build_fixture(self, root: Path) -> None:
        obj_dir = root / "native" / "CMakeFiles" / "lib.dir"
        obj_dir.mkdir(parents=True)
        (obj_dir / "audio_al_csplayer.c.obj").write_bytes(
            b"\x7fELF\x00audio_al_csplayer.c\x00sssv_al_csp_reset\x00"
            b"audio_al_music_bridge.c\x00sssv_al_music_bridge_install\x00"
            + CLEAN_MARKER + b"\x00")
        (root / "build.ninja").write_text(
            "build native/audio_al_csplayer.c.obj: C_COMPILER "
            "../switch/native/src/audio_al_csplayer.c\n", encoding="utf-8")
        (root / "libsssvnx_libultra_compat.a").write_bytes(make_ar({
            "audio_al_csplayer.c.obj": (
                b"\x7fELF\x00audio_al_csplayer.c\x00sssv_al_csp_reset"),
            "audio_al_music_bridge.c.obj": (
                b"\x7fELF\x00audio_al_music_bridge.c"),
        }))

    def test_build_dir_clean_and_stale_object_controls(self):
        with tempfile.TemporaryDirectory() as td:
            build = Path(td) / "build"
            build.mkdir()
            self._clean_build_fixture(build)
            report = self.audit.audit_build_dir(build)
            self.assertTrue(report["ok"], report["issues"])

            stale = build / "native" / "CMakeFiles" / "game.dir" / "csplayer.c.obj"
            stale.parent.mkdir(parents=True)
            stale.write_bytes(b"audio_al_csplayer.c")
            report = self.audit.audit_build_dir(build)
            self.assertFalse(report["ok"])
            self.assertTrue(any("stale proprietary csplayer file" in i
                                for i in report["issues"]))
            stale.unlink()

            # Any prefix/extension variant containing csplayer is forbidden.
            prefixed = build / "my_csplayer.cpp"
            prefixed.write_text("int x;\n", encoding="utf-8")
            self.assertFalse(self.audit.audit_build_dir(build)["ok"])
            prefixed.unlink()

            # Stale content in an innocuously named object file.
            (build / "innocent.obj").write_bytes(
                b"debug path C:/.../src.us/libultra/audio/csplayer.c")
            report = self.audit.audit_build_dir(build)
            self.assertFalse(report["ok"])
            self.assertTrue(any("proprietary_csplayer_reference" in i
                                for i in report["issues"]))
            (build / "innocent.obj").write_bytes(b"__CSPHandleMIDIMsg")
            self.assertFalse(self.audit.audit_build_dir(build)["ok"])
            (build / "innocent.obj").unlink()

            # Dependency / build metadata references.
            (build / "audio.d").write_text(
                "audio_al_csplayer.o: /pinned/src.us/libultra/audio/csplayer.c\n",
                encoding="utf-8")
            self.assertFalse(self.audit.audit_build_dir(build)["ok"])
            (build / "audio.d").unlink()
            (build / "build.ninja").write_text(
                "build csplayer.c.obj: C_COMPILER "
                "src.us/libultra/audio/csplayer.c\n", encoding="utf-8")
            self.assertFalse(self.audit.audit_build_dir(build)["ok"])
            (build / "build.ninja").write_text("clean\n", encoding="utf-8")
            self.assertTrue(self.audit.audit_build_dir(build)["ok"])

    def test_archive_negative_controls_and_parser_robustness(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            good = root / "good.a"
            good_data = make_ar({
                "audio_al_csplayer.c.obj": (
                    b"\x7fELF\x00audio_al_csplayer.c\x00sssv_al_csp_reset"),
                "audio_al_music_bridge.c.obj": (
                    b"\x7fELF\x00audio_al_music_bridge.c"),
            })
            good.write_bytes(good_data)
            members, errors = self.audit._parse_ar_members(good_data)
            self.assertEqual(errors, [])
            self.assertEqual(
                sorted(name for name, _ in members),
                ["audio_al_csplayer.c.obj", "audio_al_music_bridge.c.obj"])
            self.assertEqual(self.audit.audit_archive(good), [])
            bad_member = root / "bad_member.a"
            bad_member.write_bytes(make_ar({"csplayer.c.obj": b"x"}))
            self.assertTrue(self.audit.audit_archive(bad_member))
            bad_prefixed = root / "bad_prefixed.a"
            bad_prefixed.write_bytes(make_ar({"game_csplayer.c.obj": b"x"}))
            self.assertTrue(self.audit.audit_archive(bad_prefixed))
            bad_suffix = root / "bad_suffix.a"
            bad_suffix.write_bytes(make_ar({
                "my_audio_al_csplayer.c.obj": b"x"}))
            self.assertTrue(self.audit.audit_archive(bad_suffix))
            bad_content = root / "bad_content.a"
            bad_content.write_bytes(make_ar({
                "sneaky.o": b".../src.us/libultra/audio/csplayer.c"}))
            self.assertTrue(self.audit.audit_archive(bad_content))
            bad_symbol = root / "bad_symbol.a"
            bad_symbol.write_bytes(make_ar({"sneaky.o": b"__setUsptFromTempo"}))
            self.assertTrue(self.audit.audit_archive(bad_symbol))
            thin = root / "thin.a"
            thin.write_bytes(b"!<thin>\n")
            self.assertTrue(self.audit.audit_archive(thin))
            non_ar = root / "not_ar.a"
            non_ar.write_bytes(b"not an archive")
            self.assertTrue(self.audit.audit_archive(non_ar))
            # Negative member size / malformed long name must report issues,
            # never hang or raise.
            malformed = root / "malformed.a"
            malformed.write_bytes(
                b"!<arch>\n" + b"bad".ljust(16) + b"0".ljust(12) +
                b"0".ljust(6) + b"0".ljust(6) + b"100644".ljust(8) +
                b"-1".ljust(10) + b"`\n")
            self.assertTrue(self.audit.audit_archive(malformed))
            bad_long = root / "bad_long.a"
            bad_long.write_bytes(
                b"!<arch>\n" + b"#1/xx".ljust(16) + b"0".ljust(12) +
                b"0".ljust(6) + b"0".ljust(6) + b"100644".ljust(8) +
                b"2".ljust(10) + b"`\n" + b"ab")
            self.assertTrue(self.audit.audit_archive(bad_long))

    def test_binary_near_miss_rom_magic_is_not_flagged(self):
        with tempfile.TemporaryDirectory() as td:
            build = Path(td)
            self._clean_build_fixture(build)
            # Near-miss/random binary bytes (not source text) must not block.
            (build / "audio_random.obj").write_bytes(
                b"\x80\x37\x12\x41 random binary payload")
            self.assertTrue(self.audit.audit_build_dir(build)["ok"])

    # ---- map / ELF / NRO ------------------------------------------------
    def test_map_negative_controls(self):
        with tempfile.TemporaryDirectory() as td:
            mp = Path(td) / "sssvnx-native.map"
            clean = (
                " .text 0x0 audio_al_csplayer.c.obj\n"
                " sssv_al_csp_reset\n"
                " audio_al_music_bridge.c.obj\n"
                " sssv_al_music_bridge_install\n")
            mp.write_text(clean, encoding="utf-8")
            self.assertTrue(self.audit.audit_map(mp, True)["ok"])
            self.assertTrue(self.audit.audit_map(mp, False)["ok"])
            mp.write_text(clean + " libultra/audio/csplayer.c.obj\n",
                          encoding="utf-8")
            self.assertFalse(self.audit.audit_map(mp, True)["ok"])
            mp.write_text(clean + " __CSPHandleNextSeqEvent\n",
                          encoding="utf-8")
            self.assertFalse(self.audit.audit_map(mp, True)["ok"])
            mp.write_text(" fallback map without audio player\n",
                          encoding="utf-8")
            self.assertTrue(self.audit.audit_map(mp, False)["ok"])
            self.assertFalse(self.audit.audit_map(mp, True)["ok"])
            self.assertFalse(self.audit.audit_map(Path(td) / "missing.map",
                                                  True)["ok"])

    def test_elf_and_nro_negative_controls(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            elf = root / "native.elf"
            nro = root / "native.nro"
            clean_rel = (b"\x7fELF\x00clean-room build\x00" +
                         b"audio_al_csplayer.c\x00sssv_al_csp_reset\x00"
                         b"audio_al_music_bridge.c\x00"
                         b"sssv_al_music_bridge_install\x00" + CLEAN_MARKER)
            clean_nro = make_nro(b"\x00clean payload\x00" + CLEAN_MARKER)
            elf.write_bytes(clean_rel)
            nro.write_bytes(clean_nro)
            self.assertTrue(self.audit.audit_elf(elf, True)["ok"])
            self.assertTrue(self.audit.audit_nro(nro, True)["ok"])
            elf.write_bytes(b"\x7fELF fallback")
            nro.write_bytes(make_nro(b" fallback"))
            self.assertTrue(self.audit.audit_elf(elf, False)["ok"])
            self.assertTrue(self.audit.audit_nro(nro, False)["ok"])
            # Missing ELF player/bridge/marker pieces fail closed separately.
            bridge_only = (b"\x7fELF audio_al_music_bridge.c "
                           b"sssv_al_music_bridge_install " + CLEAN_MARKER)
            elf.write_bytes(bridge_only)
            self.assertFalse(self.audit.audit_elf(elf, True)["ok"])
            player_only = (b"\x7fELF audio_al_csplayer.c sssv_al_csp_reset "
                           + CLEAN_MARKER)
            elf.write_bytes(player_only)
            self.assertFalse(self.audit.audit_elf(elf, True)["ok"])
            no_marker = (b"\x7fELF audio_al_csplayer.c sssv_al_csp_reset "
                         b"audio_al_music_bridge.c "
                         b"sssv_al_music_bridge_install")
            elf.write_bytes(no_marker)
            report = self.audit.audit_elf(elf, True)
            self.assertFalse(report["ok"])
            self.assertTrue(any("fixed clean-room audio marker" in i
                                for i in report["issues"]))
            # NRO missing marker / bad magic / forbidden content fails.
            nro.write_bytes(make_nro(b" without marker"))
            report = self.audit.audit_nro(nro, True)
            self.assertFalse(report["ok"])
            self.assertTrue(any("marker absent" in i
                                for i in report["issues"]))
            nro.write_bytes(make_nro(b" " + CLEAN_MARKER, b"BAD0"))
            self.assertFalse(self.audit.audit_nro(nro, True)["ok"])
            nro.write_bytes(make_nro(b" my_csplayer.cpp " + CLEAN_MARKER))
            self.assertFalse(self.audit.audit_nro(nro, True)["ok"])
            elf.write_bytes(clean_rel + b" src.us/libultra/audio/csplayer.c")
            self.assertFalse(self.audit.audit_elf(elf, True)["ok"])
            elf.write_bytes(clean_rel + b" __CSPHandleNextSeqEvent")
            self.assertFalse(self.audit.audit_elf(elf, True)["ok"])
            # NRO-only audit is independent of ELF presence.
            nro.write_bytes(make_nro(b" csplayer.cpp " + CLEAN_MARKER))
            report = self.audit.run_audit(repo=REPO, nro=nro)
            self.assertFalse(report["ok"])
            self.assertFalse(report["sections"]["nro"]["ok"])

    def test_run_audit_fails_closed_when_required_inputs_missing(self):
        report = self.audit.run_audit(repo=REPO, expect_native_player=True)
        self.assertFalse(report["ok"])
        self.assertFalse(report["sections"]["requirements"]["ok"])
        missing = report["sections"]["requirements"]["issues"]
        for flag in ("--build-dir", "--stage", "--elf", "--map", "--nro"):
            self.assertTrue(any(flag in issue for issue in missing), missing)


if __name__ == "__main__":
    unittest.main()
