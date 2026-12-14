"""Tests for the project-owned libultraship shader-trace staging patch.

The diagnostic candidate must not modify the pinned libultraship-nx checkout.
Instead, switch/native/tools/stage_lus.py clones the pinned base into a
build-owned tree, applies one checked-in LF patch, verifies the exact patched
files, and CMake compiles that staged tree. The patch fixes UAM local COMDAT
signature renaming (preventing collisions with libEGL's COMDAT groups) and
adds one-shot stderr markers only when SSSVNX_NATIVE_SHADER_TRACE=1; the trace
portion is observation-only and production builds compile the markers out.

These tests are host-only and do not require the pinned checkout or a console.
"""

import pathlib
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PATCH = REPO / "switch" / "native" / "patches" / "lus-native-shader-trace.patch"

sys.path.insert(0, str(TOOLS))
try:
    import stage_lus  # noqa: E402
except ImportError:
    stage_lus = None

EXPECTED_TARGETS = (
    "cmake/dependencies/switch.cmake",
    "src/fast/backends/gfx_deko3d.cpp",
)

EXPECTED_MARKERS = (
    "worker_create_result",
    "worker_start_result",
    "worker_entry",
    "uam_init_return",
    "program_create_enter",
    "prism_template_enter",
    "prism_template_return",
    "prism_load_return",
    "prism_process_enter",
    "prism_process_return",
    "prism_build_return",
    "shader_sources_ready",
    "shader_get_enter",
    "shader_cache_lookup_enter",
    "shader_cache_hit",
    "shader_cache_miss",
    "shader_job_queued",
    "shader_wait_enter",
    "shader_result_receive",
    "shader_cache_write_enter",
    "shader_cache_write_return",
    "shader_job_received",
    "uam_compile_enter",
    "uam_compile_return",
    "shader_result_publish",
    "dksh_load_enter",
    "dksh_load_return",
    "shader_program_valid",
    "first_game_draw_enter",
    "first_game_draw_return",
    "gpu_acquire_enter",
    "gpu_acquire_return",
    "gpu_submit_enter",
    "gpu_submit_return",
    "gpu_present_enter",
    "gpu_present_return",
)


class LusStageTests(unittest.TestCase):
    def test_module_and_patch_exist(self):
        self.assertIsNotNone(stage_lus, "stage_lus.py must exist")
        self.assertTrue(PATCH.is_file(), "checked-in shader trace patch must exist")

    def test_patch_is_lf_only_and_targets_only_expected_files(self):
        data = PATCH.read_bytes()
        self.assertNotIn(b"\r", data, "patch must stay LF on Windows")
        text = data.decode("utf-8")
        self.assertEqual(stage_lus.PATCH_TARGETS, EXPECTED_TARGETS)
        for target in EXPECTED_TARGETS:
            self.assertIn(f"+++ b/{target}", text)
            text = text.replace(f"+++ b/{target}", "")
        self.assertNotIn("+++ b/", text)

    def test_patch_includes_comdat_group_signatures_in_uam_rename(self):
        added = self._added_lines(PATCH.read_text(encoding="utf-8"))
        self.assertIn("nm --defined-only ${CMAKE_BINARY_DIR}/uam/uam_all.o", added)
        self.assertIn(r'$2 == \"n\"', added)
        self.assertIn("grep -v '^_ZN3uam'", added)
        self.assertNotIn("nm --defined-only -g", added)

    @staticmethod
    def _added_lines(text):
        return "\n".join(
            line for line in text.splitlines()
            if line.startswith("+") and not line.startswith("+++")
        )

    def test_patch_contains_all_required_trace_markers(self):
        added = self._added_lines(PATCH.read_text(encoding="utf-8"))
        for marker in EXPECTED_MARKERS:
            self.assertIn(f'SSSV_NATIVE_SHADER_TRACE("{marker}', added,
                          f"missing marker {marker}")
        self.assertIn("SSSVNX_NATIVE_SHADER_TRACE", added,
                      "trace code must be compile-time gated")

    def test_patch_has_no_unsafe_runtime_waits_or_sd_writes(self):
        added = self._added_lines(PATCH.read_text(encoding="utf-8"))
        # The trace additions are observation-only: no new timeout/cancel, SD
        # write, fstream, or replacement shader path; the switch.cmake addition
        # only changes the rename-list symbol filter.
        for forbidden in ("mCv.wait_for", "fopen(", "ofstream", "svcSleepThread",
                          "std::thread", "abort(", "exit("):
            self.assertNotIn(forbidden, added)

    def test_patch_sha_and_apply_check_functions_are_fail_closed(self):
        data = PATCH.read_bytes()
        digest = stage_lus.sha256_bytes(data)
        self.assertEqual(stage_lus.verify_patch_bytes(data, digest), digest)
        with self.assertRaises(stage_lus.StageError):
            stage_lus.verify_patch_bytes(data, "0" * 64)
        with self.assertRaises(stage_lus.StageError):
            stage_lus.verify_patch_bytes(data.replace(b"\n", b"\r\n"), digest)
        self.assertEqual(stage_lus.parse_patch_targets(data.decode("utf-8")),
                         EXPECTED_TARGETS)

    def test_stage_directory_must_stay_inside_repo_out(self):
        with self.assertRaises(stage_lus.StageError):
            stage_lus.validate_stage_dir(tempfile.gettempdir())
        accepted = stage_lus.validate_stage_dir(
            str(REPO / "out" / "native" / "deps" / "test-stage"))
        out_root = (REPO / "out").resolve()
        self.assertTrue(pathlib.Path(accepted).is_relative_to(out_root))

    def test_expected_patched_hashes_cover_exact_targets(self):
        self.assertEqual(tuple(stage_lus.EXPECTED_PATCHED_SHA256.keys()),
                         EXPECTED_TARGETS)
        for digest in stage_lus.EXPECTED_PATCHED_SHA256.values():
            self.assertEqual(len(digest), 64)
            int(digest, 16)


if __name__ == "__main__":
    unittest.main()
