"""Static contract for the Session-31 diagnostic snapshot observer.

Pins the separation between the dedicated snapshot file/store and the startup
diagnostic log, the diagnostic-only build wiring, the staged LUS patch's
numeric stage codes against native_snapshot.h, and the HIL allowlist/capture
wiring. Host-only; no pinned checkout or console is required.
"""

from __future__ import annotations

import hashlib
import pathlib
import re
import sys
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
PATCH = REPO / "switch" / "native" / "patches" / "lus-native-shader-trace.patch"
TOOLS = REPO / "switch" / "native" / "tools"
HIL = REPO / "tools" / "hil"

sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(HIL))
try:
    import stage_lus  # noqa: E402
except ImportError:
    stage_lus = None
try:
    import hil_switch  # noqa: E402
except ImportError:
    hil_switch = None


def strip_c_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def diagnostic_guard_map(text: str) -> list[bool]:
    stack: list[bool] = []
    result: list[bool] = []
    for raw in text.splitlines():
        stripped = raw.strip()
        if stripped.startswith("#if"):
            stack.append("SSSVNX_NATIVE_DIAGNOSTIC" in stripped)
        elif stripped.startswith("#else"):
            if stack:
                stack[-1] = "SSSVNX_NATIVE_DIAGNOSTIC" in stripped
        elif stripped.startswith("#elif"):
            if stack:
                stack[-1] = "SSSVNX_NATIVE_DIAGNOSTIC" in stripped
        elif stripped.startswith("#endif"):
            if stack:
                stack.pop()
        result.append(any(stack))
    return result


def patch_added_by_file(text: str) -> dict[str, str]:
    sections: dict[str, list[str]] = {}
    current = None
    for line in text.splitlines():
        if line.startswith("+++ b/"):
            current = line[6:]
            sections.setdefault(current, [])
        elif current is not None and line.startswith("+") and not line.startswith("+++"):
            sections[current].append(line[1:])
    return {name: "\n".join(lines) for name, lines in sections.items()}


def guest_diag_signature(text: str) -> str:
    match = re.search(r"sssv_native_diag_guest_state\s*\(", text)
    if not match:
        return ""
    tail = text[match.end():]
    end = tail.find(");")
    if end == -1:
        return ""
    tail = tail[:end]
    params = re.findall(r"(unsigned int|int)\s+([A-Za-z_][A-Za-z0-9_]*)", tail)
    if len(params) != 13:
        return ""
    return ", ".join(f"{kind} {name}" for kind, name in params)


class SnapshotContractTest(unittest.TestCase):
    def test_snapshot_files_and_diagnostic_only_cmake_wiring(self):
        for name in ("native_snapshot.h", "native_snapshot.cpp",
                     "native_snapshot_switch.cpp"):
            self.assertTrue((SRC / name).is_file(), name)
        cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8")
        self.assertIn(
            "if(SSSVNX_NATIVE_DIAGNOSTIC)\n    target_sources(sssvnx-native PRIVATE\n"
            "        src/native_snapshot.cpp\n        src/native_snapshot_switch.cpp\n"
            "    )\nendif()", cmake)
        self.assertIn('SSSVNX_NATIVE_DIAGNOSTIC=1', cmake)
        self.assertIn(
            "    if(SSSVNX_NATIVE_DIAGNOSTIC)\n"
            "        list(APPEND _sssvnx_lus_stage_args\n"
            '            --trace-patch "${SSSVNX_LUS_TRACE_PATCH}"\n'
            '            --expected-trace-sha256 "${SSSVNX_LUS_TRACE_PATCH_SHA256}")\n'
            "    endif()", cmake)
        self.assertIn(
            "    if(SSSVNX_NATIVE_DIAGNOSTIC)\n"
            "        target_compile_definitions(libultraship PRIVATE "
            "SSSVNX_NATIVE_SHADER_TRACE=1)\n"
            "    endif()", cmake)
        # Production path still calls the direct renderer API.
        submit = (SRC / "gfx_submit.cpp").read_text(encoding="utf-8")
        self.assertIn("#else\n        window->DrawAndRunGraphicsCommands(", submit)

    def test_production_hooks_are_under_diagnostic_guard(self):
        for name in ("game_glue.cpp", "gfx_bridge.c", "gfx_submit.cpp",
                     "libultra_compat.c", "native_main.cpp"):
            text = (SRC / name).read_text(encoding="utf-8")
            guards = diagnostic_guard_map(text)
            for index, line in enumerate(text.splitlines()):
                if any(token in line for token in (
                        "native_snapshot.h", "sssv_snap_", "sssv_native_snapshot_",
                        "sssv_native_diag_guest_state",
                        "sssv_native_diag_lus_stage")):
                    self.assertTrue(guards[index],
                                    "%s:%d unguarded: %s" %
                                    (name, index + 1, line.strip()))

    def test_snapshot_path_is_independent_and_approved(self):
        header = (SRC / "native_snapshot.h").read_text(encoding="utf-8")
        paths = (SRC / "sssvnx_paths.h").read_text(encoding="utf-8")
        switch = (SRC / "native_snapshot_switch.cpp").read_text(encoding="utf-8")
        core = (SRC / "native_snapshot.cpp").read_text(encoding="utf-8")
        platform = (SRC / "platform_switch.c").read_text(encoding="utf-8")
        self.assertIn('/switch/sssv-game/native-snapshot.log', paths)
        self.assertIn('/switch/sssv-game/native-diag.log', paths)
        self.assertIn("SSSVNX_SNAPSHOT_LOG_PATH", paths)
        self.assertIn("SSSVNX_DIAG_LOG_PATH", paths)
        self.assertIn("SSSVNX_SNAPSHOT_LOG_PATH", switch)
        self.assertIn("SSSVNX_DIAG_LOG_PATH", platform)
        self.assertIn("sssvnx_paths.h", switch)
        self.assertIn("sssvnx_paths.h", platform)
        self.assertNotIn("native-diag.log", switch)
        # Dedicated store and schema, no startup_diag or exception handler use.
        self.assertIn("SssvDiagStore g_store;", switch)
        self.assertIn("sssv_diag_store_init", switch)
        self.assertIn("sssv_diag_store_open", switch)
        self.assertIn("SSSV-SNAP v1", core)
        for forbidden in ("startup_diag.h", "sssv_diag_init", "sssv_diag_record",
                          "sssv_diag_note", "__libnx_exception_handler",
                          "NetLogWrite"):
            self.assertNotIn(forbidden, switch)
            self.assertNotIn(forbidden, core)
        self.assertNotIn("__libnx_exception_handler", header)
        self.assertNotIn("sssv_diag_", core)
        self.assertNotIn("std::mutex", core)
        # No stdout/stderr/nxlink output or heap allocation in snapshot code.
        for name, text in (("core", strip_c_comments(core)),
                           ("switch", strip_c_comments(switch))):
            self.assertNotRegex(text, r"(?<![A-Za-z0-9_])f?(printf|puts)\s*\(",
                                name)
            for token in ("stdout", "stderr", "nxlink", "NetLogWrite",
                          "StartNetLog", "socketInitialize"):
                self.assertNotIn(token, text, name)
            self.assertNotIn("std::mutex", text, name)
            self.assertNotRegex(text, r"(?<![A-Za-z0-9_])malloc\s*\(")
            self.assertNotRegex(text, r"(?<![A-Za-z0-9_])calloc\s*\(")
            self.assertNotRegex(text, r"(?<![A-Za-z0-9_])realloc\s*\(")
            self.assertNotIn("new ", text)
        # Snapshot byte bound fits the HIL snapshot capture budget so header
        # identity is not lost to tail truncation.
        self.assertIn("out->max_bytes = 262144;", core)
        runner = (HIL / "nxlink_runner.py").read_text(encoding="utf-8")
        self.assertIn("hil.GAME_SNAPSHOT_LOG_PATH: 300000", runner)
        self.assertIn("DIAGNOSTIC_CAPTURE_MAX_BYTES.get(", runner)

    def test_hil_allowlists_and_capture_include_snapshot_log(self):
        self.assertIsNotNone(hil_switch)
        snapshot = "/switch/sssv-game/native-snapshot.log"
        self.assertEqual(hil_switch.check_remote_read(snapshot), snapshot)
        with self.assertRaises(hil_switch.HilError):
            hil_switch.check_remote_write(snapshot)
        with self.assertRaises(hil_switch.HilError):
            hil_switch.check_remote_write(snapshot.upper() + ".")
        with self.assertRaises(hil_switch.HilError):
            hil_switch.check_remote_read(snapshot + ".bak")
        with self.assertRaises(hil_switch.HilError):
            hil_switch.check_remote_read("/switch/sssv-game/native-snapshot.log.x")
        runner = (HIL / "nxlink_runner.py").read_text(encoding="utf-8")
        self.assertIn("hil.GAME_SNAPSHOT_LOG_PATH", runner)
        self.assertIn("SSSV-SNAP v1", runner)
        test_recovery = (HIL / "test_recovery.py").read_text(encoding="utf-8")
        self.assertIn("test_snapshot_capture_preserves_header_beyond_64k",
                      test_recovery)

    def test_lus_trace_patch_hash_and_snapshot_stage_codes(self):
        data = PATCH.read_bytes()
        self.assertNotIn(b"\r", data)
        digest = hashlib.sha256(data).hexdigest()
        cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8")
        match = re.search(
            r'set\(SSSVNX_LUS_TRACE_PATCH_SHA256\s+"([0-9A-Fa-f]{64})"\)', cmake)
        self.assertIsNotNone(match)
        self.assertEqual(digest.lower(), match.group(1).lower())
        self.assertIsNotNone(stage_lus)
        self.assertEqual(stage_lus.TRACE_PATCH_TARGETS,
                         ("src/fast/backends/gfx_deko3d.cpp",
                          "src/fast/backends/gfx_sdl2.cpp",
                          "src/fast/interpreter.cpp"))
        header = (SRC / "native_snapshot.h").read_text(encoding="utf-8")
        names = {}
        for name, value in re.findall(
                r"SSSV_SNAP_STAGE_([A-Z0-9_]+)\s*=\s*(\d+)", header):
            names[name] = int(value)
        self.assertEqual(names["LUS_INTERP_STARTFRAME"], 80)
        self.assertEqual(names["LUS_INTERP_RUN"], 81)
        self.assertEqual(names["LUS_INTERP_ENDFRAME"], 82)
        self.assertEqual(names["LUS_DEKO_STARTFRAME"], 90)
        self.assertEqual(names["LUS_DEKO_FENCE_WAIT"], 91)
        self.assertEqual(names["LUS_DEKO_ACQUIRE"], 92)
        self.assertEqual(names["LUS_DEKO_ENDFRAME"], 93)
        self.assertEqual(names["LUS_DEKO_SUBMIT"], 94)
        self.assertEqual(names["LUS_DEKO_PRESENT"], 95)
        self.assertEqual(names["LUS_DEKO_SIGNAL"], 96)
        self.assertEqual(names["LUS_DEKO_FLUSH"], 97)
        self.assertEqual(names["LUS_DEKO_FLUSH_WAIT"], 98)
        self.assertEqual(names["LUS_DEKO_DRAW"], 99)
        self.assertEqual(names["LUS_DEKO_CHECK_QUEUE"], 100)
        self.assertEqual(names["LUS_DEKO_READBACK_WAIT"], 101)
        self.assertEqual(names["LUS_DEKO_TEX_WRITE_WAIT"], 102)
        self.assertEqual(names["LUS_DEKO_SCREENSHOT_WAIT"], 103)
        self.assertEqual(names["LUS_SHADER_WAIT"], 110)
        self.assertEqual(names["LUS_SHADER_IDLE_WAIT"], 111)
        self.assertEqual(names["LUS_SHADER_COMPILE"], 112)
        self.assertEqual(names["LUS_SHADER_PUBLISH"], 113)
        self.assertEqual(names["LUS_SHADER_PROGRAM_CREATE"], 114)
        self.assertEqual(names["LUS_SHADER_GET"], 115)
        self.assertEqual(names["LUS_SHADER_BUILD"], 116)
        self.assertEqual(names["LUS_SDL_HANDLE_EVENTS"], 120)
        self.assertEqual(names["LUS_SDL_SWAP_BEGIN"], 121)
        self.assertEqual(names["LUS_SDL_PACING"], 122)
        self.assertEqual(names["LUS_SDL_PACING_SLEEP"], 123)
        text = data.decode("utf-8")
        added = "\n".join(line for line in text.splitlines()
                          if line.startswith("+") and not line.startswith("+++"))
        self.assertIn("SSSV_NATIVE_SNAP_STAGE", added)
        self.assertIn("sssv_native_diag_lus_stage", added)
        defined = set(names.values())
        for owner, stage in re.findall(
                r"SSSV_NATIVE_SNAP_STAGE\(\s*(\d+)\s*,\s*(\d+)\s*,", added):
            self.assertIn(int(owner), (0, 6))
            self.assertIn(int(stage), defined)
        sections = patch_added_by_file(text)
        deko = sections["src/fast/backends/gfx_deko3d.cpp"]
        sdl2 = sections["src/fast/backends/gfx_sdl2.cpp"]
        interp = sections["src/fast/interpreter.cpp"]
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 99, 1, lenFloats, numTris)", deko)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 95, 1, frameIndex, swapSlot)", deko)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 101, 1, 0, 0)", deko)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 102, 1, 0, 0)", deko)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 103, 1, frameIndex, 0)", deko)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(6, 111, 1, 0, 0)", deko)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(6, 112, 1,", deko)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 120, 1, 0, 0)", sdl2)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 123, 1, left, 0)", sdl2)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 80, 1, 0, 0)", interp)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE(0, 82, 2, 0, 0)", interp)
        # Hooks stay compile-time gated behind the diagnostic trace macro.
        self.assertIn("#if defined(SSSVNX_NATIVE_SHADER_TRACE)", added)
        for forbidden in ("mCv.wait_for", "fopen(", "ofstream", "svcSleepThread",
                          "std::thread", "abort(", "exit("):
            self.assertNotIn(forbidden, added)
        # Weak declaration signature in the patch matches the header.
        self.assertIn(
            "extern \"C\" void sssv_native_diag_lus_stage(unsigned int owner, "
            "unsigned int stage,", added)
        self.assertIn("unsigned int phase, long long v0,", added)
        self.assertIn("long long v1) __attribute__((weak));", added)

    def test_snapshot_status_reporting_is_guarded_and_change_only_in_main(self):
        main = (SRC / "native_main.cpp").read_text(encoding="utf-8")
        guards = diagnostic_guard_map(main)
        lines = main.splitlines()
        for index, line in enumerate(lines):
            if ("ReportSnapshotStatus" in line or
                    "ObserveSnapshotStartupStatus" in line or
                    "sssv_snap_status" in line):
                self.assertTrue(guards[index],
                                "native_main.cpp:%d unguarded status: %s" %
                                (index + 1, line.strip()))
        self.assertIn('SSSV_NATIVE_SNAPSHOT_STATUS at=%s %s', main)
        self.assertIn('ReportSnapshotStatus("progress", false);', main)
        self.assertIn('"shutdown"', main)
        self.assertIn('"startup-timeout"', main)
        # The startup observation is bounded and never joins the observer.
        self.assertIn("std::chrono::milliseconds(500)", main)
        self.assertIn("svcSleepThread(1000000ULL)", main)
        self.assertNotIn("svcWaitSynchronization", main)
        # Progress status reporting lives inside the 10 s report block, not
        # in the per-frame game path.
        progress_line = next(i for i, line in enumerate(lines)
                             if 'ReportSnapshotStatus("progress"' in line)
        window = "\n".join(lines[max(0, progress_line - 40):progress_line])
        self.assertIn(">= 10", window)
        self.assertIn("SSSV_NATIVE_PROGRESS", window)
        game_glue = (SRC / "game_glue.cpp").read_text(encoding="utf-8")
        self.assertNotIn("SNAPSHOT_STATUS", game_glue)
        self.assertNotIn("ReportSnapshotStatus", game_glue)
        # Header/status API and adapter wiring stay diagnostic-only.
        header = (SRC / "native_snapshot.h").read_text(encoding="utf-8")
        self.assertIn("SssvSnapStatus", header)
        self.assertIn("sssv_snap_status_read", header)
        self.assertIn("sssv_snap_status_format", header)
        switch = (SRC / "native_snapshot_switch.cpp").read_text(encoding="utf-8")
        self.assertIn("sssv_snap_status_note_store_failure", switch)
        self.assertIn("sssv_snap_status_note_store_close", switch)
        self.assertIn("sssv_snap_status_note_join", switch)
        # OFF builds compile none of these translation units (existing CMake
        # guard is pinned in test_snapshot_files_and_diagnostic_only_cmake_wiring).
        self.assertIn("if(SSSVNX_NATIVE_DIAGNOSTIC)\n    target_sources(sssvnx-native PRIVATE\n"
                      "        src/native_snapshot.cpp\n        src/native_snapshot_switch.cpp\n"
                      "    )\nendif()",
                      (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
                          encoding="utf-8"))

    def test_guest_hook_is_staged_only_under_diagnostic_cli_gate(self):
        stage = (TOOLS / "stage_game_sources.py").read_text(encoding="utf-8")
        self.assertIn("def transform_thread6_diag", stage)
        self.assertIn("sssv_native_diag_guest_state", stage)
        gate = stage.index("if args.diagnostic and args.overlay2_linked:")
        call = stage.index('patch_staged_text("core/thread6.c", transform_thread6_diag)')
        next_block = stage.index("    if args.overlay2_linked:", call)
        self.assertLess(gate, call)
        self.assertLess(call, next_block)
        # Declaration signature is identical in header, definition and staged extern.
        header_sig = guest_diag_signature((SRC / "native_snapshot.h").read_text(
            encoding="utf-8"))
        core_sig = guest_diag_signature((SRC / "native_snapshot.cpp").read_text(
            encoding="utf-8"))
        stage_sig = guest_diag_signature(stage)
        self.assertTrue(header_sig)
        self.assertEqual(header_sig, core_sig)
        self.assertEqual(header_sig, stage_sig)


if __name__ == "__main__":
    unittest.main()
