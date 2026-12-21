"""Tests for the production framebuffer-coherency staging and renderer wiring.

Pins the game-side consumer sync hooks (insertions only; original copies
unchanged), the production renderer service placement, the main-thread pump
servicing, shutdown abort, CMake source wiring, and production/diagnostic
staging separation.
"""

from __future__ import annotations

import difflib
import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_framebuffer_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def run_stage(args, root: Path) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(root),
         "--pin", PIN_COMMIT, "--repo", str(REPO)] + args,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace")


def assert_insertions_only(testcase, raw: str, staged: str) -> list[str]:
    raw_lines = raw.splitlines()
    staged_lines = staged.splitlines()
    inserted: list[str] = []
    matcher = difflib.SequenceMatcher(None, raw_lines, staged_lines, autojunk=False)
    for tag, i1, i2, j1, j2 in matcher.get_opcodes():
        if tag == "equal":
            continue
        testcase.assertEqual(
            tag, "insert",
            f"transform changed source lines {i1}:{i2} -> {j1}:{j2}: "
            f"{raw_lines[i1:i2]!r}")
        inserted.extend(staged_lines[j1:j2])
    return inserted


class FramebufferContractTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.header = (COMPAT / "sssvnx_framebuffer.h").read_text(encoding="utf-8")
        cls.sync_header = (SRC / "framebuffer_sync.h").read_text(encoding="utf-8")
        cls.gfx_submit = (SRC / "gfx_submit.cpp").read_text(encoding="utf-8")
        cls.game_glue = (SRC / "game_glue.cpp").read_text(encoding="utf-8")
        cls.native_main = (SRC / "native_main.cpp").read_text(encoding="utf-8")
        cls.cmake = CMAKE.read_text(encoding="utf-8")

    def test_header_declares_consumer_sync_hook(self):
        self.assertIn("int sssv_native_framebuffer_sync_consumer(void* buffer);",
                      self.header)
        self.assertIn("int sssv_native_framebuffer_sync_consumer(void* destination);",
                      self.sync_header)
        self.assertNotIn("void sssv_native_framebuffer_sync_consumer", self.header)

    def test_cmake_builds_production_framebuffer_modules(self):
        compat_block = self.cmake[self.cmake.index(
            "add_library(sssvnx_libultra_compat STATIC"):]
        compat_block = compat_block[:compat_block.index(")")]
        self.assertIn("src/framebuffer_readback.c", compat_block)
        self.assertIn("src/framebuffer_sync.cpp", compat_block)

    def test_renderer_service_runs_on_main_pump_and_reports_truthfully(self):
        self.assertIn('#include "framebuffer_readback.h"', self.gfx_submit)
        self.assertIn('#include "framebuffer_sync.h"', self.gfx_submit)
        self.assertIn("sssv_native_fb_capture(", self.gfx_submit)
        self.assertIn("ReadFramebufferToCPU(", self.gfx_submit)
        self.assertIn("sssv_native_framebuffer_sync_service_one(", self.gfx_submit)
        self.assertIn("sssv_native_framebuffer_install_service", self.gfx_submit)
        self.assertIn("sssv_native_framebuffer_install_service", self.game_glue)
        self.assertIn("sssv_native_framebuffer_sync_abort", self.native_main)
        self.assertNotIn("fb_cpu=unavailable", self.gfx_submit)
        self.assertIn("fb_cpu=coherent", self.gfx_submit)
        # The service callback must live in the renderer-owner file and never
        # call ReadFramebufferToCPU from the guest worker hook.
        submit_start = self.gfx_submit.index(
            'extern "C" int sssv_native_gfx_submit_task(void* task_ptr) {')
        service_def = self.gfx_submit.index("FramebufferReadbackService")
        self.assertLess(service_def, submit_start)
        pump_start = self.gfx_submit.index(
            'extern "C" int sssv_native_gfx_pump(uint64_t timeout_ns) {')
        service_call = self.gfx_submit.index(
            "sssv_native_framebuffer_sync_service_one(", pump_start)
        render_call = self.gfx_submit.index("RenderJob(job)", pump_start)
        self.assertLess(service_call, render_call)

    def test_no_stale_unavailable_claim_in_active_native_sources(self):
        for path in SRC.glob("*.cpp"):
            if path.name == "gfx_submit.cpp":
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            self.assertNotIn("fb_cpu=unavailable", text, str(path))


class FramebufferTransformTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        if not (PIN / "src.us").is_dir():
            raise unittest.SkipTest("pinned sssv checkout not present")

    def test_overlay1_capture_copy_transform_is_insertion_only(self):
        raw = (PIN / "src.us" / "overlay1_63C310.c").read_text(
            encoding="utf-8", errors="replace")
        transform = getattr(self.stager,
                            "transform_framebuffer_consumer_overlay1_63C310",
                            None)
        self.assertIsNotNone(transform)
        staged = transform(raw)
        self.assertIn('#include "sssvnx_framebuffer.h"', staged)
        call = "sssv_native_framebuffer_sync_consumer((void *)src);"
        self.assertEqual(staged.count(call), 1)
        func = staged[staged.index("void func_80298F1C_63C5BC"):
                      staged.index("void func_80298F1C_63C5BC") + 1200]
        self.assertLess(func.index(call), func.index("spE = 8;"))
        inserted = assert_insertions_only(self, raw, staged)
        self.assertIn(call, [line.strip() for line in inserted])
        drifted = raw.replace(
            "    src = arg0;\n    dst = arg1;\n", "    DRIFTED\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            transform(drifted)

    def test_thread6_fade_copy_transform_is_insertion_only(self):
        raw = (PIN / "src.us" / "core" / "thread6.c").read_text(
            encoding="utf-8", errors="replace")
        transform = getattr(self.stager,
                            "transform_framebuffer_consumer_thread6", None)
        self.assertIsNotNone(transform)
        staged = transform(raw)
        self.assertIn('#include "sssvnx_framebuffer.h"', staged)
        call = ("sssv_native_framebuffer_sync_consumer((void *)"
                "gFrameContext[D_80152EB8].framebuffer);")
        self.assertEqual(staged.count(call), 1)
        pos = staged.index(call)
        self.assertLess(staged.index("func_8012A400();", pos - 200), pos)
        self.assertLess(
            pos, staged.index("memcpy_sssv(gFrameContext[D_80152EB8].framebuffer"))
        inserted = assert_insertions_only(self, raw, staged)
        self.assertIn(call, [line.strip() for line in inserted])
        drifted = raw.replace(
            "            func_8012A400();\n"
            "            memcpy_sssv(gFrameContext[D_80152EB8].framebuffer, "
            "gFrameContext[D_80152EB8 ^ 1].framebuffer, sizeof(gFramebuffer[0]));\n",
            "            DRIFTED\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            transform(drifted)

    def test_overlay2_transform_injects_both_consumers_only(self):
        raw = (PIN / "src.us" / "overlay2_6A6500.c").read_text(
            encoding="utf-8", errors="replace")
        transform = getattr(self.stager,
                            "transform_framebuffer_consumer_overlay2", None)
        self.assertIsNotNone(transform)
        staged = transform(raw)
        self.assertIn('#include "sssvnx_framebuffer.h"', staged)
        pause = ("sssv_native_framebuffer_sync_consumer((void *)"
                 "D_8020428C->framebuffer);")
        swap = ("sssv_native_framebuffer_sync_consumer((void *)"
                "gFrameContext[D_80152EB8].framebuffer);")
        self.assertEqual(staged.count(pause), 1)
        self.assertEqual(staged.count(swap), 1)
        self.assertLess(staged.index(pause),
                        staged.index("func_803925D0_7A3C80((u16*)D_8020428C->framebuffer"))
        swap_pos = staged.index(swap)
        self.assertLess(staged.index("func_8012A400(); // receive some messages?",
                                     swap_pos - 300), swap_pos)
        self.assertLess(swap_pos, staged.index("memcpy_sssv(", swap_pos))
        inserted = assert_insertions_only(self, raw, staged)
        self.assertIn(pause, [line.strip() for line in inserted])
        self.assertIn(swap, [line.strip() for line in inserted])
        drifted = raw.replace(
            "            func_803925D0_7A3C80((u16*)D_8020428C->framebuffer, "
            "D_800BA760 + 0xb2e0);\n",
            "            DRIFTED\n", 1)
        with self.assertRaises((SystemExit, ValueError)):
            transform(drifted)

    def test_production_and_diagnostic_staging_carry_framebuffer_hooks(self):
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="fb_stage_", dir=tests_dir) as tmp:
            root = Path(tmp)
            for name, extra in (("prod", []), ("diag", ["--diagnostic"])):
                stage = root / name
                proc = run_stage(["--overlay2-linked"] + extra, stage)
                self.assertEqual(proc.returncode, 0, proc.stdout)
                self.assertTrue((stage / "include" / "sssvnx_framebuffer.h").is_file())
                ov1_63 = (stage / "src.us" / "overlay1_63C310.c").read_text(
                    encoding="utf-8", errors="replace")
                t6 = (stage / "src.us" / "core" / "thread6.c").read_text(
                    encoding="utf-8", errors="replace")
                ov2 = (stage / "src.us" / "overlay2_6A6500.c").read_text(
                    encoding="utf-8", errors="replace")
                self.assertIn("sssv_native_framebuffer_sync_consumer((void *)src);", ov1_63)
                self.assertIn(
                    "sssv_native_framebuffer_sync_consumer((void *)gFrameContext[D_80152EB8].framebuffer);",
                    t6)
                self.assertIn(
                    "sssv_native_framebuffer_sync_consumer((void *)D_8020428C->framebuffer);",
                    ov2)
                if name == "prod":
                    self.assertNotIn("SSSV_DIAG_STAGE_GUEST", ov1_63)
                    self.assertNotIn("SSSV_DIAG_STAGE_GUEST", ov2)
                else:
                    self.assertIn("SSSV_DIAG_STAGE_GUEST_FRAME", ov2)
                manifest = json.loads((stage / "manifest.json").read_text())
                self.assertIn("src.us/overlay1_63C310.c", manifest["code_files"])
                self.assertIn("src.us/core/thread6.c", manifest["code_files"])
                self.assertIn("src.us/overlay2_6A6500.c", manifest["code_files"])


if __name__ == "__main__":
    unittest.main()
