"""Tests for the diagnostic-only guest checkpoint staging transforms.

Pins the stage-code/name sync between native_snapshot.h and
compat/sssvnx_guest_diag.h, the exact declaration signature shared by the
header/core/compat helper, fail-closed anchors for every diagnostic transform,
guard coverage in the staged diagnostic tree, and absence of all diagnostic
hooks from the production staged tree. No ROM is required.
"""

from __future__ import annotations

import importlib.util
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"

STAGE_PAIRS = {
    "GUEST_FRAME": "GUEST_FRAME_STAGE",
    "GUEST_SCRIPT": "GUEST_SCRIPT",
    "GUEST_ENTITY": "GUEST_ENTITY",
    "GUEST_COLLISION": "GUEST_COLLISION",
    "GUEST_PARTICLE": "GUEST_PARTICLE",
    "GUEST_PROGRESS": "GUEST_PROGRESS",
    "GUEST_SYNC": "GUEST_SYNC",
    "GUEST_THREAD7_SYNC": "GUEST_THREAD7_SYNC",
    "GUEST_WORLD": "GUEST_WORLD",
    "GUEST_GAMEPLAY": "GUEST_GAMEPLAY",
}


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_guest_diag_test", TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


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


def checkpoint_signature(text: str) -> str:
    match = re.search(r"sssv_native_diag_guest_checkpoint\s*\(", text)
    if not match:
        return ""
    tail = text[match.end():]
    end = tail.find(");")
    if end == -1:
        return ""
    params = re.findall(
        r"(unsigned int|unsigned long long|long long)\s+([A-Za-z_][A-Za-z0-9_]*)",
        tail[:end])
    if len(params) != 11:
        return ""
    return ", ".join(f"{kind} {name}" for kind, name in params)


def checkpoint_call_arg_counts(text: str) -> list[int]:
    """Return the top-level argument count of every guest checkpoint call."""
    counts: list[int] = []
    for match in re.finditer(r"sssv_native_diag_guest_checkpoint\s*\(", text):
        depth = 1
        args = 1
        i = match.end()
        while i < len(text) and depth > 0:
            ch = text[i]
            if ch == "(":
                depth += 1
            elif ch == ")":
                depth -= 1
            elif ch == "," and depth == 1:
                args += 1
            i += 1
        if depth == 0:
            counts.append(args)
    return counts


def run_stage(args, root: Path) -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(root),
         "--pin", PIN_COMMIT, "--repo", str(REPO)] + args,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, encoding="utf-8", errors="replace")


class GuestDiagnosticStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.snapshot_h = (SRC / "native_snapshot.h").read_text(
            encoding="utf-8")
        cls.snapshot_cpp = (SRC / "native_snapshot.cpp").read_text(
            encoding="utf-8")
        cls.guest_h = (COMPAT / "sssvnx_guest_diag.h").read_text(
            encoding="utf-8")

    def test_stage_codes_and_signature_are_synchronized(self):
        enum_values = {
            name: int(value)
            for name, value in re.findall(
                r"SSSV_SNAP_STAGE_([A-Z0-9_]+)\s*=\s*(\d+)", self.snapshot_h)
        }
        for compat_name, enum_name in STAGE_PAIRS.items():
            pattern = r"#define\s+SSSV_DIAG_STAGE_" + compat_name + r"\s+(\d+)u"
            m = re.search(pattern, self.guest_h)
            self.assertIsNotNone(m, compat_name)
            self.assertEqual(int(m.group(1)), enum_values[enum_name],
                             "%s stage code sync" % compat_name)
        for name in ("GUEST_FRAME_STAGE", "GUEST_SCRIPT", "GUEST_ENTITY",
                     "GUEST_COLLISION", "GUEST_PARTICLE", "GUEST_PROGRESS",
                     "GUEST_SYNC", "GUEST_THREAD7_SYNC", "GUEST_WORLD",
                     "GUEST_GAMEPLAY"):
            self.assertIn(name, enum_values)
        header_sig = checkpoint_signature(self.snapshot_h)
        core_sig = checkpoint_signature(self.snapshot_cpp)
        compat_sig = checkpoint_signature(self.guest_h)
        self.assertTrue(header_sig)
        self.assertEqual(header_sig, core_sig)
        self.assertEqual(header_sig, compat_sig)
        names = re.findall(
            r"SSSV_SNAP_STAGE_([A-Z0-9_]+): return \"([^\"]+)\"",
            self.snapshot_cpp)
        stage_names = dict(names)
        for enum_name, text_name in (
                ("GUEST_FRAME_STAGE", "guest.frame_stage"),
                ("GUEST_SCRIPT", "guest.script"),
                ("GUEST_ENTITY", "guest.entity"),
                ("GUEST_COLLISION", "guest.collision"),
                ("GUEST_PARTICLE", "guest.particle"),
                ("GUEST_PROGRESS", "guest.progress"),
                ("GUEST_SYNC", "guest.sync"),
                ("GUEST_THREAD7_SYNC", "guest.thread7_sync"),
                ("GUEST_WORLD", "guest.world"),
                ("GUEST_GAMEPLAY", "guest.gameplay")):
            self.assertEqual(stage_names[enum_name], text_name)

    def test_cmake_requires_all_diagnostic_staged_files(self):
        cmake = CMAKE.read_text(encoding="utf-8")
        for rel in ("overlay2_6A6500.c", "overlay2_725D10.c",
                    "overlay2_6D9AF0.c", "sssv/collist2.c",
                    "sssv/collision.c", "overlay2_6DCA10.c",
                    "overlay2_707310.c", "overlay2_7558F0.c",
                    "overlay2_6AB090.c"):
            self.assertIn(rel, cmake)

    def test_transforms_fail_closed_on_pinned_anchor_drift(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        cases = [
            ("overlay2_725D10.c", self.stager.transform_overlay2_script_diag,
             "temp_v0 = execute_entity_command(arg0);"),
            ("overlay2_6D9AF0.c", self.stager.transform_animal_update_diag,
             "for (i = 0; i < gNumAnimalsInLevel; i++) {"),
            ("sssv/collist2.c", self.stager.transform_collist2_diag,
             "    e = D_803DA2F0;\n    while (e != NULL) {\n"),
            ("sssv/collision.c", self.stager.transform_collision_diag,
             "for (i = 0; i < 40; i++) {"),
            ("overlay2_6DCA10.c", self.stager.transform_particle_diag,
             "for (sp7E2 = 0; sp7E2 < 0xFF; sp7E2++) {"),
            ("overlay2_707310.c", self.stager.transform_707310_diag,
             "run_entity_script(arg0);"),
            ("overlay2_7558F0.c", self.stager.transform_world_build_diag,
             "    gSPEndDisplayList(opaqueDL++);\n"
             "    gSPEndDisplayList(translucentDL++);\n}"),
            ("overlay2_6AB090.c",
             self.stager.transform_world_cell_pass_diag,
             "build_visible_world_cell_queue(gCameras[gCameraId].eyeX, "
             "gCameras[gCameraId].eyeZ, gCameras[gCameraId].eyeY);"),
        ]
        for rel, transform, anchor in cases:
            with self.subTest(file=rel):
                text = (PIN / "src.us" / rel).read_text(
                    encoding="utf-8", errors="replace")
                staged = transform(text)
                self.assertIn("sssv_native_diag_guest_checkpoint", staged)
                self.assertIn("sssvnx_guest_diag.h", staged)
                drifted = text.replace(anchor, "DRIFTED_ANCHOR", 1)
                self.assertNotEqual(drifted, text)
                with self.assertRaises((SystemExit, ValueError)):
                    transform(drifted)

    def test_diagnostic_and_production_staging_isolation(self):
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned checkout not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="guest_diag_stage_",
                                         dir=tests_dir) as tmp:
            root = Path(tmp)
            diag_stage = root / "diag"
            proc = run_stage(["--overlay2-linked", "--diagnostic"], diag_stage)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            expected_markers = {
                "overlay2_6A6500.c": "SSSV_DIAG_STAGE_GUEST_GAMEPLAY",
                "overlay2_725D10.c": "SSSV_DIAG_STAGE_GUEST_SCRIPT",
                "overlay2_6D9AF0.c": "SSSV_DIAG_STAGE_GUEST_ENTITY",
                "sssv/collist2.c": "SSSV_DIAG_STAGE_GUEST_COLLISION",
                "sssv/collision.c": "SSSV_DIAG_STAGE_GUEST_COLLISION",
                "overlay2_6DCA10.c": "SSSV_DIAG_STAGE_GUEST_PARTICLE",
                "overlay2_707310.c": "SSSV_DIAG_STAGE_GUEST_ENTITY",
                "core/thread6.c": "SSSV_DIAG_STAGE_GUEST_SYNC",
                "overlay2_7558F0.c": "SSSV_DIAG_STAGE_GUEST_WORLD",
                "overlay2_6AB090.c": "SSSV_DIAG_STAGE_GUEST_WORLD",
            }
            for rel, marker in expected_markers.items():
                staged = (diag_stage / "src.us" / rel).read_text(
                    encoding="utf-8", errors="replace")
                self.assertIn(marker, staged, rel)
                self.assertIn("sssv_native_diag_guest_checkpoint", staged, rel)
                if rel == "sssv/collision.c":
                    self.assertIn(
                        "sssv-nx N08 deleted-entity collision-cell guard",
                        staged)
                call_args = checkpoint_call_arg_counts(staged)
                self.assertTrue(call_args, rel)
                self.assertTrue(all(count == 11 for count in call_args),
                                "%s checkpoint call arity: %r" % (rel, call_args))
                guards = diagnostic_guard_map(staged)
                for i, line in enumerate(staged.splitlines()):
                    if ("sssv_native_diag_guest_checkpoint" in line or
                            "sssvnx_guest_diag.h" in line):
                        self.assertTrue(guards[i],
                                        "%s:%d unguarded hook: %s" %
                                        (rel, i + 1, line.strip()))
            progress = (diag_stage / "src.us" / "overlay2_725D10.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertIn("SSSV_DIAG_STAGE_GUEST_PROGRESS", progress)
            frame_diag = (diag_stage / "src.us" /
                          "overlay2_6A6500.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertIn("SSSV_DIAG_STAGE_GUEST_FRAME", frame_diag)
            self.assertIn("SSSV_DIAG_STAGE_GUEST_GAMEPLAY", frame_diag)
            thread6 = (diag_stage / "src.us" / "core/thread6.c").read_text(
                encoding="utf-8", errors="replace")
            self.assertIn("SSSV_DIAG_STAGE_GUEST_THREAD7_SYNC", thread6)
            self.assertTrue(
                (diag_stage / "include" / "sssvnx_guest_diag.h").is_file())
            diag_manifest = json.loads(
                (diag_stage / "manifest.json").read_text(encoding="utf-8"))
            overlay_files = diag_manifest["overlay2_code_files"]
            self.assertEqual(len(overlay_files), len(set(overlay_files)),
                             "diagnostic manifest has duplicate overlay entries")
            for rel, _marker in expected_markers.items():
                if rel in ("core/thread6.c",):
                    continue
                self.assertIn("src.us/" + rel, overlay_files, rel)

            prod_stage = root / "prod"
            proc = run_stage(["--overlay2-linked"], prod_stage)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            for rel in ("overlay2_725D10.c", "overlay2_6D9AF0.c",
                        "sssv/collist2.c", "overlay2_7558F0.c",
                        "overlay2_6AB090.c"):
                self.assertFalse(
                    (prod_stage / "src.us" / rel).exists(),
                    "diagnostic-only staged file leaked into production: " + rel)
            # overlay2_6A6500.c is staged in production for the read-only
            # scene observation hook, but must carry no diagnostic hooks.
            prod_ov2 = prod_stage / "src.us" / "overlay2_6A6500.c"
            self.assertTrue(
                prod_ov2.is_file(),
                "production overlay2 scene observation file missing")
            prod_ov2_text = prod_ov2.read_text(encoding="utf-8",
                                               errors="replace")
            self.assertIn("sssv_native_scene_observe_overlay2(", prod_ov2_text)
            for forbidden in ("sssv_native_diag_guest_state",
                              "sssv_native_diag_guest_checkpoint",
                              "sssvnx_guest_diag.h", "sssvDiagOverlay2",
                              "SSSV_NATIVE_OVERLAY2"):
                self.assertNotIn(forbidden, prod_ov2_text)
            prod_collision = prod_stage / "src.us" / "sssv" / "collision.c"
            self.assertTrue(
                prod_collision.is_file(),
                "production staging must include the guarded collision.c")
            prod_collision_text = prod_collision.read_text(
                encoding="utf-8", errors="replace")
            self.assertIn(
                "sssv-nx N08 deleted-entity collision-cell guard",
                prod_collision_text)
            self.assertIn(
                "if (arg0->collisionGridCells[0] == 0x7FFF) {",
                prod_collision_text)
            for rel in ("overlay2_6DCA10.c", "overlay2_707310.c",
                        "core/thread6.c"):
                text = (prod_stage / "src.us" / rel).read_text(
                    encoding="utf-8", errors="replace")
                self.assertNotIn("sssv_native_diag_guest_checkpoint", text, rel)
                self.assertNotIn("sssvnx_guest_diag.h", text, rel)
            # No production staged source may reference the diagnostic hooks.
            self.assertFalse(
                (prod_stage / "include" / "sssvnx_guest_diag.h").exists(),
                "diagnostic helper header leaked into production staging")
            for path in (prod_stage / "src.us").rglob("*.c"):
                text = path.read_text(encoding="utf-8", errors="replace")
                self.assertNotIn("sssv_native_diag_guest_checkpoint", text,
                                 str(path))
                self.assertNotIn("sssvnx_guest_diag.h", text, str(path))
            for path in (prod_stage / "include").rglob("*"):
                if path.is_file():
                    self.assertNotIn("guest_checkpoint",
                                     path.read_text(encoding="utf-8",
                                                    errors="replace"),
                                     str(path))
            prod_manifest = json.loads(
                (prod_stage / "manifest.json").read_text(encoding="utf-8"))
            prod_overlay = prod_manifest["overlay2_code_files"]
            self.assertEqual(len(prod_overlay), len(set(prod_overlay)))
            self.assertIn("src.us/overlay2_6A6500.c", prod_overlay)
            for rel in ("src.us/overlay2_725D10.c",
                        "src.us/overlay2_6D9AF0.c",
                        "src.us/sssv/collist2.c",
                        "src.us/sssv/collision.c",
                        "src.us/overlay2_7558F0.c",
                        "src.us/overlay2_6AB090.c"):
                self.assertNotIn(rel, prod_overlay)
            # The production base code list records the guarded collision.c
            # exactly once (no duplicate from diagnostic or legacy additions).
            self.assertEqual(
                prod_manifest["code_files"].count("src.us/sssv/collision.c"),
                1)

            # Default staging (no overlay2/diagnostic flags) must still carry
            # the unconditional deleted-entity guard and the manifest entry.
            default_stage = root / "default"
            proc = run_stage([], default_stage)
            self.assertEqual(proc.returncode, 0, proc.stdout)
            default_collision = (default_stage / "src.us" / "sssv" /
                                 "collision.c")
            self.assertTrue(
                default_collision.is_file(),
                "default staging must include the guarded collision.c")
            default_text = default_collision.read_text(
                encoding="utf-8", errors="replace")
            self.assertIn(
                "sssv-nx N08 deleted-entity collision-cell guard", default_text)
            self.assertIn(
                "if (arg0->collisionGridCells[0] == 0x7FFF) {", default_text)
            self.assertNotIn("sssv_native_diag_guest_checkpoint", default_text)
            default_manifest = json.loads(
                (default_stage / "manifest.json").read_text(encoding="utf-8"))
            self.assertEqual(
                default_manifest["code_files"].count(
                    "src.us/sssv/collision.c"), 1)


if __name__ == "__main__":
    unittest.main()
