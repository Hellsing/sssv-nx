"""Staging/contract regressions for S47-V02 rig MODELVIEW balance and world state.

Pinned src.us/sssv/dan.c render_rig_instance_xlu() leaks one MODELVIEW PUSH
relative to its POPs (4 pushes vs 3 pops for DMA variant 4 arg7==2; 7 pushes
vs 6 pops for arg7!=2 variants, plus an unconditional second middle-joint push
that only idx==4 needs). Pinned overlay2_6A6500.c then displays gXluDL before
the geometry-only world-cell passes without re-emitting world state. The
staged copies must restore the caller's stack depth for every variant and
re-emit the canonical world projection/MODELVIEW before gXluDL, the opaque
world pass and the translucent world pass. These tests pin the exact
fail-closed transforms, stager wiring and fresh-stage output. No ROM data or
console is used.
"""

from __future__ import annotations

import importlib.util
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PINS = REPO / "switch" / "native" / "pins.cmake"
CMAKE = REPO / "switch" / "native" / "CMakeLists.txt"


def _pin_commit() -> str:
    match = re.search(r'set\(SSSVNX_SSSV_PIN "([0-9a-f]{40})"',
                      PINS.read_text(encoding="utf-8"))
    if match is None:
        raise RuntimeError("SSSVNX_SSSV_PIN missing from pins.cmake")
    return match.group(1)


PIN_COMMIT = _pin_commit()
BARRIER = "setup_frame_render_state(gDisplayListContext, &gMainDL);"


def load_stager():
    spec = importlib.util.spec_from_file_location(
        "stage_game_sources_rig_modelview_test",
        TOOLS / "stage_game_sources.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _function(text: str, signature: str) -> str:
    start = text.find(signature)
    if start < 0:
        raise AssertionError("function signature missing: " + signature)
    brace = text.find("{", start)
    depth = 0
    for index in range(brace, len(text)):
        char = text[index]
        if char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                return text[start:index + 1]
    raise AssertionError("unterminated function: " + signature)


class RigModelviewStagingTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stager = load_stager()
        cls.stager_text = (TOOLS / "stage_game_sources.py").read_text(
            encoding="utf-8")
        dan = PIN / "src.us" / "sssv" / "dan.c"
        frame = PIN / "src.us" / "overlay2_6A6500.c"
        cls.pinned_dan = (dan.read_text(encoding="utf-8", errors="replace")
                          if dan.is_file() else None)
        cls.pinned_frame = (frame.read_text(encoding="utf-8",
                                            errors="replace")
                            if frame.is_file() else None)

    def test_dan_rig_transform_balances_all_variants(self):
        self.assertTrue(hasattr(self.stager,
                                "transform_dan_rig_modelview_balance"))
        if self.pinned_dan is None:
            self.skipTest("pinned dan.c not present")
        out = self.stager.transform_dan_rig_modelview_balance(self.pinned_dan)
        self.assertNotEqual(out, self.pinned_dan)
        body = _function(out, "void render_rig_instance_xlu(")
        pushed_guard = (
            "    if (idx == 4) {\n"
            "        append_rig_modelview_transform_xlu(\n"
            "            1,\n"
            "            gRigPoseStates[arg7][1].current.pos[0],\n"
            "            gRigPoseStates[arg7][1].current.pos[1],\n"
            "            gRigPoseStates[arg7][1].current.pos[2],\n"
            "            gRigPoseStates[arg7][1].current.rot[0],\n"
            "            gRigPoseStates[arg7][1].current.rot[1],\n"
            "            gRigPoseStates[arg7][1].current.rot[2]\n"
            "        );\n"
            "    }"
        )
        self.assertEqual(body.count(pushed_guard), 1)
        # The part-7 pose transform remains unconditional.
        self.assertIn(
            "    append_rig_modelview_transform_xlu(\n"
            "        1,\n"
            "        gRigPoseStates[arg7][1].current.pos[0],\n"
            "        gRigPoseStates[arg7][1].current.pos[1],\n"
            "        gRigPoseStates[arg7][1].current.pos[2],\n"
            "        gRigPoseStates[arg7][1].current.rot[0],\n"
            "        gRigPoseStates[arg7][1].current.rot[1],\n"
            "        gRigPoseStates[arg7][1].current.rot[2]\n"
            "    );\n"
            "    gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][7]);",
            body)
        tail = (
            "    gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][9]);\n"
            "    /* sssv-nx S47-V02: balanced MODELVIEW stack: two pops close the\n"
            "       part-7/part-9 chains, variant 4 closes its extra joint push,\n"
            "       and the final pop returns to the caller's stack depth. */\n"
            "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
            "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
            "    if (idx == 4) {\n"
            "        gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
            "    }\n"
            "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);"
        )
        self.assertEqual(body.count(tail), 1)
        # PR #169 adds a BUGFIX-only pop before the part-7 transform. The
        # production build keeps BUGFIX off (AVOID_UB on), so the effective
        # path retains the existing S47-V02 balance correction without stacking
        # the two fixes. The raw staged body has seven pop statements; exactly
        # one sits inside the inactive #ifdef BUGFIX block.
        self.assertNotIn("-DBUGFIX", self.stager_text)
        self.assertEqual(body.count("gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);"), 7)
        bugfix_pop = (
            "#ifdef BUGFIX\n"
            "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
            "#endif\n"
        )
        self.assertEqual(body.count(bugfix_pop), 1)
        stripped = body.replace(bugfix_pop, "", 1)
        self.assertEqual(
            stripped.count("gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);"), 6)
        # Static path counts: variant-4 emits 4 pushes vs 3 base + 1 conditional
        # pop; the non-variant-4 paths emit 3 pushes vs 3 pops. arg7==2 skips
        # the net-zero part-8 and part-10 push/pop pairs; arg7!=2 keeps both
        # paired, so both remain balanced.
        self.assertEqual(body.count("if (idx == 4)"), 2)
        self.assertIn(
            "void render_rig_instance_xlu(", body)
        cmake_text = CMAKE.read_text(encoding="utf-8")
        defines = cmake_text[cmake_text.index("set(SSSVNX_GAME_DEFINES"):
                              cmake_text.index("set(SSSVNX_GAME_INCLUDES")]
        self.assertIn("AVOID_UB", defines)
        self.assertNotIn("BUGFIX", defines)
        self.assertNotIn(
            "    gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][9]);\n"
            "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
            "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
            "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
            "}", body)
        # The transform is idempotent and re-application fails closed.
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_dan_rig_modelview_balance(out)

    def test_world_cell_state_barrier_transform_exact_anchors(self):
        self.assertTrue(hasattr(self.stager,
                                "transform_world_cell_state_barrier"))
        if self.pinned_frame is None:
            self.skipTest("pinned overlay2_6A6500.c not present")
        out = self.stager.transform_world_cell_state_barrier(
            self.pinned_frame)
        self.assertEqual(out.count(BARRIER), 4)  # frame setup + 3 barriers
        ordered = [
            "        gSPDisplayList(gMainDL++, &gDisplayListContext->gXluDL);",
            "            draw_visible_world_cell_opaque_pass(gDisplayListContext);",
            "        draw_visible_world_cell_translucent_pass(gDisplayListContext);",
        ]
        positions = [out.index(line) for line in ordered]
        self.assertEqual(positions, sorted(positions))
        for line in ordered:
            idx = out.index(line)
            before = out[:idx]
            self.assertIn(BARRIER + "\n", before)
            prior = out.rfind(BARRIER + "\n")
            self.assertLess(idx - prior, len(line) + 80)
            # barrier is the closest preceding statement to the anchor
            segment = out[prior + len(BARRIER) + 1:idx]
            self.assertNotIn("gSPDisplayList", segment)
            self.assertNotIn("draw_visible_world_cell_", segment)
        # Unrelated call sites are unchanged.
        self.assertIn("setup_world_perspective_6AB090(gDisplayListContext);",
                      out)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_world_cell_state_barrier(out)

    def test_transforms_fail_closed_on_missing_duplicate_and_drift(self):
        if self.pinned_dan is None or self.pinned_frame is None:
            self.skipTest("pinned sources not present")
        dan = self.pinned_dan
        # Drifted part-9 display-list command (tail anchor no longer matches).
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_dan_rig_modelview_balance(
                dan.replace(
                    "    gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][9]);\n"
                    "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);",
                    "    gSPDisplayList(gXluDL++, gRigPartDisplayLists[idx][8]);\n"
                    "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);",
                    1))
        # Duplicate middle-joint block.
        start = dan.index(
            "    if (arg7 != 2) {\n"
            "        append_rig_modelview_transform_xlu(\n"
            "            1,\n"
            "            gRigPoseStates[arg7][2]")
        end = dan.index("    if (arg7 == 1) {", start) + len(
            "    if (arg7 == 1) {")
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_dan_rig_modelview_balance(
                dan + "\n" + dan[start:end] + "\n")
        # Already transformed body fails closed.
        transformed = self.stager.transform_dan_rig_modelview_balance(dan)
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_dan_rig_modelview_balance(transformed)

        frame = self.pinned_frame
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_world_cell_state_barrier(
                frame.replace(
                    "        gSPDisplayList(gMainDL++, &gDisplayListContext->gXluDL);",
                    "        gSPDisplayList(gMainDL++, &gDisplayListContext->gOpaqueDL);",
                    1))
        with self.assertRaises((SystemExit, ValueError)):
            self.stager.transform_world_cell_state_barrier(
                frame.replace(
                    "        draw_visible_world_cell_translucent_pass(gDisplayListContext);",
                    "        draw_visible_world_cell_translucent_pass(gDisplayListContext);\n"
                    "        draw_visible_world_cell_translucent_pass(gDisplayListContext);",
                    1))

    def test_stager_wires_transforms_and_fresh_stage_output(self):
        self.assertIn(
            'stage_transformed("sssv/dan.c", '
            'transform_dan_rig_modelview_balance)', self.stager_text)
        self.assertIn("transform_world_cell_state_barrier", self.stager_text)
        self.assertIn("patch_staged_text(\"overlay2_6A6500.c\",", self.stager_text)
        cmake = CMAKE.read_text(encoding="utf-8")
        self.assertIn("sssv/dan.c", cmake)
        self.assertIn("overlay2_6A6500.c", cmake)
        if not (PIN / "src.us").is_dir():
            self.skipTest("pinned sssv checkout not present")
        if self.pinned_dan is None or self.pinned_frame is None:
            self.skipTest("pinned dan.c or overlay2_6A6500.c not present")
        tests_dir = REPO / "out" / "native" / "tests"
        tests_dir.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(
                prefix="rig_modelview_stage_", dir=tests_dir) as tmp:
            stage = Path(tmp) / "stage"
            proc = subprocess.run(
                [sys.executable, str(TOOLS / "stage_game_sources.py"),
                 "--sssv", str(PIN), "--stage", str(stage),
                 "--pin", PIN_COMMIT, "--repo", str(REPO),
                 "--overlay2-linked", "--overlay2-groups", "particles"],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                encoding="utf-8", errors="replace")
            self.assertEqual(proc.returncode, 0, proc.stdout)
            staged_dan = (stage / "src.us" / "sssv" / "dan.c").read_text(
                encoding="utf-8")
            staged_frame = (stage / "src.us" / "overlay2_6A6500.c").read_text(
                encoding="utf-8")
            self.assertIn("if (idx == 4) {", staged_dan)
            self.assertEqual(staged_dan.count("if (idx == 4) {"), 2)
            staged_body = staged_dan[
                staged_dan.index("void render_rig_instance_xlu("):]
            bugfix_pop = (
                "#ifdef BUGFIX\n"
                "    gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);\n"
                "#endif\n"
            )
            self.assertEqual(
                staged_body.count("gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);"),
                7)
            self.assertEqual(staged_body.count(bugfix_pop), 1)
            self.assertEqual(
                staged_body.replace(bugfix_pop, "", 1).count(
                    "gSPPopMatrix(gXluDL++, G_MTX_MODELVIEW);"),
                6)
            self.assertEqual(staged_frame.count(BARRIER), 4)
            self.assertEqual(staged_frame.count("world-state barrier"), 3)
            self.assertNotIn("if (idx == 4) {", self.pinned_dan)
            self.assertEqual(self.pinned_frame.count(BARRIER), 1)


if __name__ == "__main__":
    unittest.main()
