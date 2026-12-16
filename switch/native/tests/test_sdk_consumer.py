"""Consumer-side contract tests for the libultraship-nx SDK fork integration.

Verifies SSSV-NX consumes Hellsing/libultraship-nx at an exact clean commit,
preserves pin verification, applies no SDK patches/staging, routes diagnostic
builds through the SDK's generic diagnostics option and consumer bridge, and
retired the redundant consumer-side SDK workarounds.
"""

from __future__ import annotations

import pathlib
import re
import subprocess
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
NATIVE = REPO / "switch" / "native"
SRC = NATIVE / "src"
FORK = REPO.parent / "sssv-native" / "libultraship-nx-fork"
UPSTREAM_BASE = "90af8e5d52e0999048d5a24256c2d242e5a3a4bc"


def read(path: pathlib.Path) -> str:
    return path.read_text(encoding="utf-8")


class SdkConsumerTests(unittest.TestCase):
    def test_pin_and_direct_sdk_consumption(self):
        pins = read(NATIVE / "pins.cmake")
        match = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', pins)
        self.assertIsNotNone(match)
        pin = match.group(1)
        self.assertNotEqual(pin, UPSTREAM_BASE)
        self.assertIn(UPSTREAM_BASE, pins)
        cmake = read(NATIVE / "CMakeLists.txt")
        self.assertIn("Hellsing/libultraship-nx", cmake)
        self.assertIn("sssvnx_verify_git_pin(\"SSSVNX_LIBULTRASHIP\"", cmake)
        self.assertIn('add_subdirectory("${SSSVNX_LIBULTRASHIP_SRC}" lus EXCLUDE_FROM_ALL)', cmake)
        self.assertNotIn("SSSVNX_LUS_STAGE_DIR", cmake)
        self.assertNotIn("SSSVNX_LUS_EFFECTIVE_SRC", cmake)
        self.assertNotIn("stage_lus", cmake)
        self.assertNotIn("stage_imgui", cmake)
        self.assertNotIn("lus-native-uam-isolation", cmake)
        self.assertNotIn("lus-native-render-fix", cmake)
        self.assertNotIn("lus-native-shader-trace", cmake)
        self.assertNotIn("SSSVNX_NATIVE_SHADER_TRACE", cmake)
        self.assertNotIn("SSSVNX_STAGE_IMGUI", cmake)
        self.assertNotIn("SSSVNX_IMGUI_STAGE_DIR", cmake)

    def test_retired_patch_and_workaround_files_absent(self):
        for rel in ("tools/stage_lus.py", "tools/stage_imgui.py",
                    "patches/lus-native-uam-isolation.patch",
                    "patches/lus-native-render-fix.patch",
                    "patches/lus-native-shader-trace.patch",
                    "compat/annex_k.h",
                    "tests/test_lus_stage.py",
                    "tests/test_lus_render_patch.py",
                    "tests/build_lus_render_fix_host_test.py",
                    "tests/lus_render_fix_host_test.cpp"):
            self.assertFalse((NATIVE / rel).exists(), rel)
        cmake = read(NATIVE / "CMakeLists.txt")
        for retired in ("SSSVNX_REQUIRE_MSYS2_TOOLS", "HAVE_CLONEFILE",
                        "HAVE_FICLONERANGE", "annex_k.h",
                        "POSITION_INDEPENDENT_CODE", "target_link_libraries(sssvnx-native PRIVATE glad)",
                        "compat/dlfcn"):
            self.assertNotIn(retired, cmake)

    def test_diagnostic_bridge_is_consumer_owned_and_generic_sdk_option_controlled(self):
        cmake = read(NATIVE / "CMakeLists.txt")
        self.assertIn("set(LUS_ENABLE_RENDER_DIAGNOSTICS", cmake)
        self.assertIn("set(_sssvnx_lus_diagnostics \"ON\")", cmake)
        self.assertIn("set(_sssvnx_lus_diagnostics \"OFF\")", cmake)
        bridge = read(SRC / "lus_diag_bridge.cpp")
        self.assertIn("Fast::SetRenderDiagnostics", bridge)
        self.assertIn("Fast::SetRenderDiagChannelEnabled", bridge)
        self.assertIn("sssv_native_diag_lus_stage", bridge)
        self.assertIn("SSSV_NATIVE_SHADER_TRACE", bridge)
        self.assertIn("SSSV_NATIVE_INTERP_TRACE", bridge)
        self.assertIn("SSSV_NATIVE_DK_TRACE", bridge)
        self.assertIn("#if defined(SSSVNX_NATIVE_DIAGNOSTIC)", bridge)
        platform = read(SRC / "lus_platform.cpp")
        self.assertIn("sssv_native_lus_diag_register();", platform)
        self.assertIn("sssv_native_lus_diag_unregister();", platform)
        submit = read(SRC / "gfx_submit.cpp")
        self.assertNotIn("sssv_native_diag_interp_trace_enabled", submit)
        self.assertIn("sssv_native_lus_diag_set_trace_enabled(true)", submit)
        self.assertIn("sssv_native_lus_diag_set_trace_enabled(false)", submit)
        bridge_header = read(SRC / "lus_diag_bridge.h")
        self.assertNotIn("snapshot", bridge_header.lower())

    def test_build_script_drops_consumer_sdk_staging_and_msys2_requirement(self):
        script = read(NATIVE / "tools" / "build_native.ps1")
        for retired in ("LusStageDir", "ImGuiStageDir", "SSSVNX_IMGUI_SEED",
                        "SSSVNX_LUS_STAGE_DIR", "SSSVNX_IMGUI_STAGE_DIR",
                        "msys2Bin", "SSSVNX_REQUIRE_MSYS2"):
            self.assertNotIn(retired, script)
        self.assertIn("python", script)

    def test_fork_checkout_identity_and_pin(self):
        self.assertTrue(FORK.is_dir(),
                        f"required SDK fork checkout missing: {FORK}")
        pins = read(NATIVE / "pins.cmake")
        pin = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', pins).group(1)
        head = subprocess.run(["git", "-C", str(FORK), "rev-parse", "HEAD"],
                              capture_output=True, text=True)
        self.assertEqual(head.returncode, 0, head.stderr)
        self.assertEqual(head.stdout.strip(), pin)
        status = subprocess.run(["git", "-C", str(FORK), "status", "--porcelain",
                                 "--untracked-files=all"],
                                capture_output=True, text=True)
        self.assertEqual(status.returncode, 0, status.stderr)
        self.assertEqual(status.stdout.strip(), "",
                         "SDK fork checkout must have no staged, unstaged or untracked changes")
        diff = subprocess.run(["git", "-C", str(FORK), "diff", "--ignore-cr-at-eol",
                               "HEAD", "--quiet"],
                              capture_output=True, text=True)
        self.assertEqual(diff.returncode, 0,
                         "SDK fork checkout differs from pinned HEAD")
        remotes = subprocess.run(["git", "-C", str(FORK), "remote", "-v"],
                                 capture_output=True, text=True)
        self.assertIn("https://github.com/Hellsing/libultraship-nx.git", remotes.stdout)
        self.assertIn("https://github.com/MintCarasique/libultraship-nx.git", remotes.stdout)
        ancestor = subprocess.run(
            ["git", "-C", str(FORK), "merge-base", "--is-ancestor",
             UPSTREAM_BASE, pin],
            capture_output=True, text=True)
        self.assertEqual(ancestor.returncode, 0, "pinned SDK commit must descend from upstream base")


if __name__ == "__main__":
    unittest.main()
