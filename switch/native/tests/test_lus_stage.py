"""Tests for the project-owned libultraship staging patches.

The diagnostic and production candidates must not modify the pinned
libultraship-nx checkout. Instead, switch/native/tools/stage_lus.py clones the
pinned base into a build-owned tree, applies the checked-in LF isolation patch
(unconditionally) and optionally the checked-in LF shader-trace patch, verifies
the exact patched files, and CMake compiles that staged tree.

Three separate patches are required:

* lus-native-uam-isolation.patch targets only cmake/dependencies/switch.cmake
  and fixes the UAM rename list to cover the union of defined external symbols
  (including GNU unique type lowercase ``u``) and the actual private COMDAT
  ``.group`` signatures extracted from ``readelf --section-groups``, excluding
  public ``^_ZN3uam`` symbols. It must not use ``nm --defined-only -g``.
* lus-native-render-fix.patch is mandatory in production and diagnostic builds:
  it adds include/fast/n64_rdp.h and fixes prim-depth normalization/flush,
  independent alpha computation vs blending, and dynamic blend_color.a alpha
  compare across the interpreter, all four shader templates and backends.
* lus-native-shader-trace.patch targets src/fast/backends/gfx_deko3d.cpp,
  src/fast/backends/gfx_sdl2.cpp and src/fast/interpreter.cpp and adds
  compile-time-gated, observation-only stderr markers, weak atomic snapshot
  stage hooks and a bounded first-job interpreter/backend step trace under
  SSSVNX_NATIVE_SHADER_TRACE; production builds compile the markers out. Its
  diff is stacked on top of the render-fix production tree.

These tests are host-only and do not require the pinned checkout or a console.
"""

import hashlib
import pathlib
import re
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PATCH_DIR = REPO / "switch" / "native" / "patches"
ISOLATION_PATCH = PATCH_DIR / "lus-native-uam-isolation.patch"
RENDER_PATCH = PATCH_DIR / "lus-native-render-fix.patch"
TRACE_PATCH = PATCH_DIR / "lus-native-shader-trace.patch"

sys.path.insert(0, str(TOOLS))
try:
    import stage_lus  # noqa: E402
except ImportError:
    stage_lus = None

EXPECTED_ISOLATION_TARGETS = (
    "cmake/dependencies/switch.cmake",
)
EXPECTED_RENDER_TARGETS = (
    "include/fast/backends/gfx_deko3d.h",
    "include/fast/backends/gfx_direct3d_common.h",
    "include/fast/backends/gfx_metal.h",
    "include/fast/backends/gfx_opengl.h",
    "include/fast/backends/gfx_rendering_api.h",
    "include/fast/interpreter.h",
    "include/fast/n64_rdp.h",
    "src/fast/backends/gfx_deko3d.cpp",
    "src/fast/backends/gfx_direct3d11.cpp",
    "src/fast/backends/gfx_metal.cpp",
    "src/fast/backends/gfx_opengl.cpp",
    "src/fast/interpreter.cpp",
    "src/fast/shaders/deko3d/default.shader.glsl",
    "src/fast/shaders/directx/default.shader.hlsl",
    "src/fast/shaders/metal/default.shader.metal",
    "src/fast/shaders/opengl/default.shader.glsl",
)
EXPECTED_TRACE_TARGETS = (
    "src/fast/backends/gfx_deko3d.cpp",
    "src/fast/backends/gfx_sdl2.cpp",
    "src/fast/interpreter.cpp",
)
EXPECTED_PRODUCTION_TARGETS = tuple(dict.fromkeys(
    EXPECTED_ISOLATION_TARGETS + EXPECTED_RENDER_TARGETS))
EXPECTED_DIAGNOSTIC_TARGETS = tuple(dict.fromkeys(
    EXPECTED_ISOLATION_TARGETS + EXPECTED_RENDER_TARGETS + EXPECTED_TRACE_TARGETS))
# Compatibility name used by the legacy patch tests below.
EXPECTED_TARGETS = EXPECTED_TRACE_TARGETS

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
    @staticmethod
    def _patch_bytes(path):
        if not path.is_file():
            raise AssertionError(f"checked-in patch must exist: {path}")
        return path.read_bytes()

    @staticmethod
    def _added_lines(text):
        return "\n".join(
            line for line in text.splitlines()
            if line.startswith("+") and not line.startswith("+++")
        )

    def test_module_and_all_patches_exist(self):
        self.assertIsNotNone(stage_lus, "stage_lus.py must exist")
        self._patch_bytes(ISOLATION_PATCH)
        self._patch_bytes(RENDER_PATCH)
        self._patch_bytes(TRACE_PATCH)

    def test_stage_lus_separates_isolation_and_trace_targets(self):
        self.assertIsNotNone(stage_lus, "stage_lus.py must exist")
        self.assertEqual(stage_lus.ISOLATION_PATCH_TARGETS,
                         EXPECTED_ISOLATION_TARGETS)
        self.assertEqual(stage_lus.RENDER_PATCH_TARGETS,
                         EXPECTED_RENDER_TARGETS)
        self.assertEqual(stage_lus.TRACE_PATCH_TARGETS,
                         EXPECTED_TRACE_TARGETS)
        isolated = set(stage_lus.ISOLATION_PATCH_TARGETS)
        stacked = set(stage_lus.RENDER_PATCH_TARGETS) | set(
            stage_lus.TRACE_PATCH_TARGETS)
        self.assertFalse(isolated & stacked,
                         "isolation targets must stay disjoint from render/trace")

    def test_patches_are_lf_only_and_target_only_expected_files(self):
        cases = (
            (ISOLATION_PATCH, EXPECTED_ISOLATION_TARGETS),
            (RENDER_PATCH, EXPECTED_RENDER_TARGETS),
            (TRACE_PATCH, EXPECTED_TRACE_TARGETS),
        )
        for path, expected_targets in cases:
            with self.subTest(patch=path.name):
                data = self._patch_bytes(path)
                self.assertNotIn(b"\r", data, "patch must stay LF on Windows")
                text = data.decode("utf-8")
                for target in expected_targets:
                    self.assertIn(f"+++ b/{target}", text)
                    text = text.replace(f"+++ b/{target}", "")
                self.assertNotIn("+++ b/", text,
                                 "patch must target only the expected files")

    def test_isolation_patch_uses_nm_defined_only_without_global_filter(self):
        added = self._added_lines(
            self._patch_bytes(ISOLATION_PATCH).decode("utf-8"))
        self.assertIn("nm --defined-only ${CMAKE_BINARY_DIR}/uam/uam_all.o",
                      added)
        self.assertNotIn("nm --defined-only -g", added)
        self.assertIn(r'$2 == \"n\"', added)
        # GNU unique symbols are reported with lowercase type "u".
        self.assertTrue(
            r'$2 == \"u\"' in added
            or "/^[A-Za-z]$/" in added
            or "/^[A-Za-z]/" in added,
            "isolation rename filter must include GNU unique lowercase 'u'",
        )
        self.assertIn("grep -v '^_ZN3uam'", added)

    def test_isolation_patch_covers_comdat_group_signatures_from_readelf(self):
        added = self._added_lines(
            self._patch_bytes(ISOLATION_PATCH).decode("utf-8"))
        self.assertIn("readelf", added)
        self.assertIn("--section-groups", added)
        self.assertTrue(
            "COMDAT group section" in added or ".group" in added,
            "COMDAT group signatures must be extracted from readelf output",
        )
        self.assertIn("grep -v '^_ZN3uam'", added)
        self.assertIn("uam_rename.txt", added)
        self.assertIn("--redefine-syms=${CMAKE_BINARY_DIR}/uam/uam_rename.txt",
                      added)
        self.assertIn("uamp_", added)

    def test_isolation_patch_does_not_contain_shader_trace_code(self):
        added = self._added_lines(
            self._patch_bytes(ISOLATION_PATCH).decode("utf-8"))
        self.assertNotIn("SSSV_NATIVE_SHADER_TRACE", added)
        self.assertNotIn("SSSVNX_NATIVE_SHADER_TRACE", added)

    def test_trace_patch_contains_all_required_trace_markers(self):
        added = self._added_lines(
            self._patch_bytes(TRACE_PATCH).decode("utf-8"))
        for marker in EXPECTED_MARKERS:
            self.assertIn(f'SSSV_NATIVE_SHADER_TRACE("{marker}', added,
                          f"missing marker {marker}")
        self.assertIn("#if defined(SSSVNX_NATIVE_SHADER_TRACE)", added,
                      "trace code must be compile-time gated")
        self.assertIn("SSSVNX_NATIVE_SHADER_TRACE", added,
                      "trace code must be compile-time gated")
        self.assertNotIn("nm --defined-only", added,
                         "trace patch must not carry isolation pipeline code")

    def test_trace_patch_contains_bounded_overlay2_step_markers(self):
        added = self._added_lines(
            self._patch_bytes(TRACE_PATCH).decode("utf-8"))
        self.assertIn('#define SSSV_NATIVE_INTERP_TRACE', added)
        self.assertIn('#define SSSV_NATIVE_DK_TRACE', added)
        for marker in ("run_enter", "step n=", "tri1_enter", "tri1_shader_lookup",
                       "import_enter", "loadblock_enter", "loadtile_enter",
                       "texrect_enter", "flush_enter", "draw_enter",
                       "upload_texture_enter", "flushandwait_enter",
                       "startframe_fence_wait_enter", "endframe_submit_enter"):
            self.assertIn(marker, added, f"missing marker {marker}")
        self.assertIn("sssv_native_diag_interp_trace_enabled", added,
                      "step markers must be gated by the first-job hook")
        self.assertIn("gSssvInterpTraceLines < 4096", added)
        self.assertIn("gSssvDkTraceLines < 4096", added)
        self.assertIn("SSSV_NATIVE_SNAP_STAGE", added)
        self.assertIn("sssv_native_diag_lus_stage", added)
        self.assertIn("+++ b/src/fast/backends/gfx_sdl2.cpp",
                      self._patch_bytes(TRACE_PATCH).decode("utf-8"))
        self.assertIn('SSSV_NATIVE_INTERP_TRACE("import_ci8_loop_enter', added)
        self.assertIn('SSSV_NATIVE_DK_TRACE("flushandwait_wait_enter', added)

    def test_trace_patch_has_no_unsafe_runtime_waits_or_sd_writes(self):
        added = self._added_lines(
            self._patch_bytes(TRACE_PATCH).decode("utf-8"))
        # The trace additions are observation-only: no new timeout/cancel, SD
        # write, fstream, thread or replacement shader path.
        for forbidden in ("mCv.wait_for", "fopen(", "ofstream", "svcSleepThread",
                          "std::thread", "abort(", "exit("):
            self.assertNotIn(forbidden, added)

    def test_patch_sha_and_apply_check_functions_are_fail_closed(self):
        self.assertIsNotNone(stage_lus, "stage_lus.py must exist")
        cases = (
            (ISOLATION_PATCH, EXPECTED_ISOLATION_TARGETS),
            (RENDER_PATCH, EXPECTED_RENDER_TARGETS),
            (TRACE_PATCH, EXPECTED_TRACE_TARGETS),
        )
        for path, expected_targets in cases:
            with self.subTest(patch=path.name):
                data = self._patch_bytes(path)
                digest = stage_lus.sha256_bytes(data)
                self.assertEqual(stage_lus.verify_patch_bytes(data, digest),
                                 digest)
                with self.assertRaises(stage_lus.StageError):
                    stage_lus.verify_patch_bytes(data, "0" * 64)
                with self.assertRaises(stage_lus.StageError):
                    stage_lus.verify_patch_bytes(
                        data.replace(b"\n", b"\r\n"), digest)
                self.assertEqual(
                    stage_lus.parse_patch_targets(data.decode("utf-8")),
                    expected_targets,
                )

    def test_stage_directory_must_stay_inside_repo_out(self):
        self.assertIsNotNone(stage_lus, "stage_lus.py must exist")
        with self.assertRaises(stage_lus.StageError):
            stage_lus.validate_stage_dir(tempfile.gettempdir())
        accepted = stage_lus.validate_stage_dir(
            str(REPO / "out" / "native" / "deps" / "test-stage"))
        out_root = (REPO / "out").resolve()
        self.assertTrue(pathlib.Path(accepted).is_relative_to(out_root))

    def test_expected_patched_hashes_cover_exact_targets(self):
        self.assertIsNotNone(stage_lus, "stage_lus.py must exist")
        self.assertEqual(set(stage_lus.EXPECTED_PATCHED_SHA256),
                         set(EXPECTED_PRODUCTION_TARGETS))
        self.assertEqual(set(stage_lus.EXPECTED_DIAGNOSTIC_PATCHED_SHA256),
                         set(EXPECTED_DIAGNOSTIC_TARGETS))
        for digest in list(stage_lus.EXPECTED_PATCHED_SHA256.values()) + list(
                stage_lus.EXPECTED_DIAGNOSTIC_PATCHED_SHA256.values()):
            self.assertEqual(len(digest), 64)
            int(digest, 16)
        # The trace patch modifies two overlapping files; diagnostic hashes
        # must differ from production for those files.
        for rel in ("src/fast/backends/gfx_deko3d.cpp",
                    "src/fast/interpreter.cpp"):
            self.assertNotEqual(
                stage_lus.EXPECTED_PATCHED_SHA256[rel],
                stage_lus.EXPECTED_DIAGNOSTIC_PATCHED_SHA256[rel])

    def test_cmake_patch_paths_and_hashes_match_checked_in_files(self):
        cmake = (REPO / "switch" / "native" / "CMakeLists.txt").read_text(
            encoding="utf-8")
        for var, path in (("SSSVNX_LUS_ISOLATION_PATCH_SHA256", ISOLATION_PATCH),
                          ("SSSVNX_LUS_RENDER_PATCH_SHA256", RENDER_PATCH),
                          ("SSSVNX_LUS_TRACE_PATCH_SHA256", TRACE_PATCH)):
            match = re.search(
                r'set\(' + var + r'\s+"([0-9A-Fa-f]{64})"\)', cmake)
            self.assertIsNotNone(match, f"missing {var} in CMakeLists.txt")
            actual = hashlib.sha256(path.read_bytes()).hexdigest()
            self.assertEqual(match.group(1).lower(), actual, var)
        self.assertIn('--render-patch "${SSSVNX_LUS_RENDER_PATCH}"', cmake)
        self.assertIn(
            '--expected-render-sha256 "${SSSVNX_LUS_RENDER_PATCH_SHA256}"', cmake)
        self.assertIn('"${SSSVNX_LUS_RENDER_PATCH}"', cmake)

    def test_normalize_patch_target_line_endings_only_touches_targets(self):
        self.assertIsNotNone(stage_lus, "stage_lus.py must exist")
        with tempfile.TemporaryDirectory() as tmp:
            repo = pathlib.Path(tmp)
            target = repo / "src" / "template.glsl"
            target.parent.mkdir(parents=True)
            target.write_bytes(b"a\r\nb\rc\n")
            other = repo / "other.txt"
            other.write_bytes(b"keep\r\n")
            stage_lus.normalize_patch_target_line_endings(
                str(repo), [{"targets": ("src/template.glsl",)}])
            self.assertEqual(target.read_bytes(), b"a\nb\nc\n")
            self.assertEqual(other.read_bytes(), b"keep\r\n")


if __name__ == "__main__":
    unittest.main()
