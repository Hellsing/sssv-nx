#!/usr/bin/env python3
"""Static contract for Session-28 overlay-2 graphics diagnostics.

The production Session-27 baseline stalled with no further marker after the
second texture reload and token low-pointer warning. The generic task log is
capped at eight tasks, the draw-stage mirror was consumed by the first title
frame, and the overlay-2 GFX arm was consumed only at first callee entry. This
test pins the improved diagnostic contract:

* every overlay-2 GFX marker is compiled only under SSSVNX_NATIVE_DIAGNOSTIC;
* the armed overlay-2 task traces bridge idle wait, translation, publication,
  dequeue, renderer preparation, all 12 instrumented draw stages, draw return,
  presentation, worker return and scheduler done;
* production still calls Fast3dWindow::DrawAndRunGraphicsCommands directly;
* off-main-thread diagnostics use stdout only (no durable diag writer).
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"


def diagnostic_guard_map(text: str) -> list[bool]:
    """Return per-line whether the active #if stack includes SSSVNX_NATIVE_DIAGNOSTIC."""
    lines = text.splitlines()
    stack: list[bool] = []
    result: list[bool] = []
    for raw in lines:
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


MARKER_FORMATS = [
    "SSSV_NATIVE_OVERLAY2_GFX_TASK_ENTER accepted=%u microcode=%s bytes=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_IDLE_WAIT_ENTER accepted=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_IDLE_WAIT_RETURN accepted=%u rc=%d\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_TRANSLATE_ENTER accepted=%u bytes=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_TRANSLATE_RETURN accepted=%u ok=%d packets=%zu used_words=%zu\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_SUBMIT seq=%u accepted=%u microcode=%s bytes=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_WORKER_RETURN seq=%u status=%d\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_SCHED_DONE seq=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_DEQUEUED seq=%u words=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_RENDER_ENTER seq=%u words=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_DRAW seq=%u words=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_STAGE %s seq=%u\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_DRAW_RETURN seq=%u ok=%d\\n",
    "SSSV_NATIVE_OVERLAY2_GFX_PRESENT seq=%u game_frames=%llu\\n",
]


class Overlay2GfxDiagContractTest(unittest.TestCase):
    def setUp(self):
        self.submit = (SRC / "gfx_submit.cpp").read_text(encoding="utf-8")
        self.compat = (SRC / "libultra_compat.c").read_text(encoding="utf-8")
        self.header = (SRC / "gfx_bridge.h").read_text(encoding="utf-8")

    def assert_marker_guarded_by(self, marker, condition):
        pattern = re.compile(
            re.escape(condition) + r"[^{]*\{(?:(?!\}).)*?" + re.escape(marker),
            re.S)
        self.assertTrue(pattern.search(self.submit),
                        "marker not enclosed by %s: %s" % (condition, marker))

    def test_required_markers_are_diagnostic_only(self):
        lines = self.submit.splitlines()
        guards = diagnostic_guard_map(self.submit)
        for fmt in MARKER_FORMATS:
            needle = '"' + fmt + '"'
            hits = [i for i, line in enumerate(lines) if needle in line]
            self.assertEqual(len(hits), 1, "marker literal count: " + fmt)
            self.assertTrue(guards[hits[0]], "marker outside diagnostic guard: " + fmt)

    def test_markers_are_gated_by_tracked_job_or_task_conditions(self):
        task_markers = ("TASK_ENTER", "IDLE_WAIT_ENTER", "IDLE_WAIT_RETURN",
                        "TRANSLATE_ENTER", "TRANSLATE_RETURN", "SUBMIT",
                        "WORKER_RETURN")
        for name in task_markers:
            self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_" + name,
                                          "if (diag_overlay2_task)")
        self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_DEQUEUED",
                                      "if (job.diag_overlay2_tracked != 0)")
        self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_RENDER_ENTER",
                                      "if (diag_overlay2_job)")
        self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_DRAW",
                                      "if (diag_overlay2_job)")
        self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_DRAW_RETURN",
                                      "if (diag_overlay2_job)")
        self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_PRESENT",
                                      "if (diag_overlay2_job)")
        self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_STAGE",
                                      "if (overlay2_trace)")
        self.assert_marker_guarded_by("SSSV_NATIVE_OVERLAY2_GFX_SCHED_DONE",
                                      "if (posted && seq >= 0)")
        self.assertIn("const bool diag_overlay2_job = job.diag_overlay2_tracked != 0;",
                      self.submit)

    def test_submit_stage_order_and_exact_formats(self):
        for fmt in MARKER_FORMATS:
            needle = '"' + fmt + '"'
            self.assertEqual(self.submit.count(needle), 1, needle)
        submit_fn = self.submit[self.submit.index("int sssv_native_gfx_submit_task"):]
        submit_slice = submit_fn[:submit_fn.index("int sssv_native_gfx_pump")]
        order = ["TASK_ENTER", "IDLE_WAIT_ENTER", "IDLE_WAIT_RETURN",
                 "TRANSLATE_ENTER", "TRANSLATE_RETURN", "SUBMIT",
                 "WORKER_RETURN"]
        positions = [submit_slice.index("SSSV_NATIVE_OVERLAY2_GFX_" + name)
                     for name in order]
        self.assertEqual(positions, sorted(positions))
        render_slice = self.submit[self.submit.index("int RenderJob("):
                                   self.submit.index("}  // namespace")]
        render_order = ["RENDER_ENTER", "DRAW seq=", "DRAW_RETURN", "PRESENT"]
        rpos = [render_slice.index("SSSV_NATIVE_OVERLAY2_GFX_" + name)
                for name in render_order]
        self.assertEqual(rpos, sorted(rpos))
        pump_slice = self.submit[self.submit.index("int sssv_native_gfx_pump"):
                                 self.submit.index("uint64_t sssv_native_game_frames")]
        self.assertLess(pump_slice.index("SSSV_NATIVE_OVERLAY2_GFX_DEQUEUED"),
                        pump_slice.index("const int status = RenderJob(job);"))

    def test_armed_job_is_rearmable_and_sequence_correlated(self):
        # A bounded budget tracks the first N overlay-2 tasks after each arm
        # (entry and reload), not only the first task. The per-job diagnostic
        # flag is carried through the bridge copy, so main-thread correlation
        # never relies on a peeked or reused bridge sequence.
        self.assertIn("kDiagOverlay2MaxTrackedTasks", self.submit)
        self.assertIn("g_diagOverlay2RemainingTasks", self.submit)
        self.assertIn("DiagOverlay2BeginTask", self.submit)
        self.assertIn("compare_exchange_weak", self.submit)
        budget = re.search(r"constexpr int kDiagOverlay2MaxTrackedTasks = (\d+);",
                           self.submit)
        self.assertIsNotNone(budget)
        self.assertGreater(int(budget.group(1)), 1)
        self.assertLessEqual(int(budget.group(1)), 8)
        self.assertIn("g_diagOverlay2RemainingTasks.store(kDiagOverlay2MaxTrackedTasks)",
                      self.submit)
        self.assertIn("job.diag_overlay2_tracked = diag_overlay2_task ? 1 : 0;",
                      self.submit)
        self.assertNotIn("DiagOverlay2IsTracked", self.submit)
        self.assertNotIn("g_diagOverlay2TrackedSeqs", self.submit)
        for old in ("g_diagOverlay2Armed", "g_diagOverlay2SubmitSeq",
                    "g_diagOverlay2DequeuedSeq", "g_diagOverlay2DrawSeq",
                    "g_diagOverlay2PresentSeq", "DequeuedLogged",
                    "DrawLogged", "PresentLogged"):
            self.assertNotIn(old, self.submit)
        # Worker path markers cannot call the main-thread-only durable writer.
        submit_fn = self.submit[self.submit.index("int sssv_native_gfx_submit_task"):]
        submit_to_pump = submit_fn[:submit_fn.index("int sssv_native_gfx_pump")]
        self.assertNotIn("sssv_diag_", submit_to_pump)
        self.assertEqual(self.submit.count("sssv_diag_note_int("), 3)

    def test_overlay2_stage_trace_and_production_path_preserved(self):
        self.assertIn("bool overlay2_trace", self.submit)
        self.assertIn("SSSV_NATIVE_OVERLAY2_GFX_STAGE %s seq=%u\\n", self.submit)
        self.assertIn("sssv_native::DrawStageName(stage)", self.submit)
        self.assertIn("RunInstrumentedDrawStages(", self.submit)
        self.assertIn("window->DrawAndRunGraphicsCommands(", self.submit)
        self.assertIn("DrawFirstFrameInstrumented(window.get(), job,",
                      self.submit)
        # Production branch remains the direct renderer call.
        prod = self.submit[self.submit.index("#else\n        window->DrawAndRunGraphicsCommands"):]
        self.assertTrue(prod.startswith(
            "#else\n        window->DrawAndRunGraphicsCommands("))

    def test_bridge_header_prototype_is_diagnostic_only(self):
        header = (SRC / "gfx_bridge.h").read_text(encoding="utf-8")
        self.assertIn("sssv_native_gfx_diag_overlay2_scheduler_done", header)
        lines = header.splitlines()
        guards = diagnostic_guard_map(header)
        hits = [i for i, line in enumerate(lines)
                if "sssv_native_gfx_diag_overlay2_scheduler_done" in line]
        self.assertEqual(len(hits), 1)
        self.assertTrue(guards[hits[0]], "bridge diag prototype outside diag guard")
        field_hits = [i for i, line in enumerate(lines)
                      if "diag_overlay2_tracked" in line]
        self.assertEqual(len(field_hits), 1)
        self.assertTrue(guards[field_hits[0]],
                        "bridge diag job field outside diag guard")

    def test_scheduler_done_hook_is_diagnostic_only_and_after_send(self):
        guard = diagnostic_guard_map(self.compat)
        lines = self.compat.splitlines()
        # A weak declaration keeps diagnostic LINK_GAME=OFF platform builds
        # linkable; the wrapper null-checks it before every call.
        self.assertIn("void sssv_native_gfx_diag_overlay2_scheduler_done(int posted) "
                      "__attribute__((weak));", self.header)
        self.assertIn("sssv_native_gfx_diag_overlay2_scheduler_done != NULL",
                      self.compat)
        self.assertIn("sssv_native_gfx_diag_overlay2_scheduler_done(posted);",
                      self.compat)
        self.assertEqual(
            self.compat.count("diag_overlay2_scheduler_done(0);"), 2)
        self.assertEqual(
            self.compat.count("diag_overlay2_scheduler_done(1);"), 1)
        for index, line in enumerate(lines):
            if ("sssv_native_gfx_diag_overlay2_scheduler_done" in line or
                    "diag_overlay2_scheduler_done(" in line):
                self.assertTrue(guard[index],
                                "scheduler done hook outside diag guard line %d"
                                % (index + 1))
        send = next(i for i, line in enumerate(lines)
                    if "osSendMesg(completion_queue, completion_message" in line)
        posted = next(i for i, line in enumerate(lines)
                      if "diag_overlay2_scheduler_done(1);" in line)
        self.assertLess(send, posted)
        # Failure branches clear a pending tracked completion instead of
        # printing a stale SCHED_DONE on a later unrelated send.
        cleared = [i for i, line in enumerate(lines)
                   if "diag_overlay2_scheduler_done(0);" in line]
        self.assertEqual(len(cleared), 2)
        missing = next(i for i, line in enumerate(lines)
                       if "completion_queue == NULL || completion_message == NULL" in line)
        self.assertTrue(all(i > missing for i in cleared))
        self.assertGreater(cleared[-1], send)
        # Pending sequence is stored only for a successful worker job and is
        # consumed exactly once.
        self.assertIn("if (job_rc == 0) {", self.submit)
        self.assertIn("g_diagOverlay2DoneSeq.exchange(-1)", self.submit)
        self.assertIn("if (posted && seq >= 0)", self.submit)
        # No diagnostic string literal is compiled into production.
        for line in lines:
            if "SSSV_NATIVE_OVERLAY2_GFX_" in line:
                self.fail("marker literal unexpectedly present in libultra_compat.c")


if __name__ == "__main__":
    unittest.main()
