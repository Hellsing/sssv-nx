"""Console-free tests for the overlay2 gameplay/menu marker parser.

The native route emits three presentation-correlated marker families:
  * SSSV_NATIVE_SCENE_PRESENTED          (unchanged session-37 baseline)
  * SSSV_NATIVE_SCENE_DETAIL_PRESENTED   (session 43 overlay2 menu/load/player)
  * SSSV_NATIVE_GAMEPLAY_PROGRESS        (bounded gameplay/input telemetry)
These tests pin field parsing, strict ordering/anomaly handling and the
source-backed menu/gameplay predicates used by the interactive observer.
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import observe_gameplay as og  # noqa: E402
import test_observe_production as top  # noqa: E402

RUN_ID = "nxlink-test-gameplay"


def detail(frame, seq=None, *, src=2, state=0, overlay_state=2, level=36,
           loaded=199, lready=0, c0426=0, overlay_id=0, menu0=0, mflow=0,
           mscreen=3, manim=0, msub=0, mchoice=0, bank=0, curlev=0,
           animals=0, pok=0, pid=61, pstate=0, pmove=0, pcan=0,
           input_mode=0, init=0, progress=0):
    if seq is None:
        seq = frame - 1
    return (
        f"SSSV_NATIVE_SCENE_DETAIL_PRESENTED frame={frame} seq={seq} src={src} "
        f"state={state} overlay_state={overlay_state} level={level} "
        f"loaded={loaded} lready={lready} c0426={c0426} overlay_id={overlay_id} "
        f"menu0={menu0} mflow={mflow} mscreen={mscreen} manim={manim} "
        f"msub={msub} mchoice={mchoice} bank={bank} curlev={curlev} "
        f"animals={animals} pok={pok} pid={pid} pstate={pstate} "
        f"pmove={pmove} pcan={pcan} input_mode={input_mode} init={init} "
        f"progress={progress}")


def progress_line(frame, seq=None, *, level=1, loaded=1, menu0=0,
                  input_mode=0, init=0, lready=1, progress=3, animals=2,
                  pok=1, pid=33, px=100, py=20, pz=-50, phead=64,
                  phealth=127, pmove=1, pstate=2, pcan=1, pad=0, ga=0, gb=0,
                  glr=0, gdp=0, sx=0, sy=0, gtick=500, tasks=0, pow=0):
    if seq is None:
        seq = frame - 1
    return (
        f"SSSV_NATIVE_GAMEPLAY_PROGRESS frame={frame} seq={seq} level={level} "
        f"loaded={loaded} menu0={menu0} input_mode={input_mode} init={init} "
        f"lready={lready} progress={progress} animals={animals} pok={pok} "
        f"pid={pid} px={px} py={py} pz={pz} phead={phead} phealth={phealth} "
        f"pmove={pmove} pstate={pstate} pcan={pcan} pad={pad} ga={ga} gb={gb} "
        f"glr={glr} gdp={gdp} sx={sx} sy={sy} gtick={gtick} tasks={tasks} "
        f"pow={pow}")


def bank_select_detail(frame, seq=None, **kw):
    base = dict(menu0=1, mflow=0, mscreen=3, msub=0, mchoice=0, bank=0,
                curlev=0, level=36, input_mode=0)
    base.update(kw)
    return detail(frame, seq, **base)


def bank_menu_detail(frame, seq=None, **kw):
    base = dict(menu0=1, mflow=0, mscreen=3, msub=1, mchoice=0, bank=0,
                curlev=0, level=36, input_mode=0)
    base.update(kw)
    return detail(frame, seq, **base)


def gameplay_ready_detail(frame, **kw):
    base = dict(menu0=0, mflow=0, mscreen=4, level=1, loaded=1, lready=1,
                animals=2, pok=1, pid=33, pstate=2, pmove=1, pcan=1,
                input_mode=0, init=0, c0426=0)
    base.update(kw)
    return detail(frame, **base)


class ParserTest(unittest.TestCase):
    def test_detail_parse_exact_including_signed_fields(self):
        line = detail(123, 122, mscreen=-4, manim=7, curlev=0, pid=33,
                      pstate=2, pmove=3, pcan=1, pok=1, bank=2)
        rec = og.parse_detail(line)
        self.assertIsNotNone(rec)
        self.assertEqual(rec["frame"], 123)
        self.assertEqual(rec["seq"], 122)
        self.assertEqual(rec["src"], 2)
        self.assertEqual(rec["mscreen"], -4)
        self.assertEqual(rec["manim"], 7)
        self.assertEqual(rec["bank"], 2)
        self.assertEqual(rec["pok"], 1)
        self.assertEqual(rec["pid"], 33)
        self.assertEqual(rec["pstate"], 2)
        self.assertEqual(rec["pmove"], 3)
        self.assertEqual(rec["pcan"], 1)
        self.assertEqual(rec["line"], line)

    def test_detail_parse_rejects_malformed(self):
        good = detail(10)
        self.assertIsNone(og.parse_detail(good.replace("frame=10", "frame=x")))
        self.assertIsNone(og.parse_detail(good + " extra=1"))
        self.assertIsNone(og.parse_detail(good.replace(" seq=9", "")))
        self.assertIsNone(og.parse_detail("SSSV_NATIVE_SCENE_DETAIL_PRESENTED"))
        self.assertIsNone(og.parse_progress(good))

    def test_progress_parse_exact_and_negative_fields(self):
        line = progress_line(500, 499, px=-123, py=45, pz=-67, phead=-5,
                             phealth=99, pad=0x8000, ga=1, sx=-60, sy=42)
        rec = og.parse_progress(line)
        self.assertIsNotNone(rec)
        self.assertEqual(rec["frame"], 500)
        self.assertEqual(rec["seq"], 499)
        self.assertEqual(rec["px"], -123)
        self.assertEqual(rec["py"], 45)
        self.assertEqual(rec["pz"], -67)
        self.assertEqual(rec["phead"], -5)
        self.assertEqual(rec["pad"], 0x8000)
        self.assertEqual(rec["ga"], 1)
        self.assertEqual(rec["sx"], -60)
        self.assertEqual(rec["sy"], 42)
        self.assertIsNone(og.parse_progress(line + " tail"))
        self.assertIsNone(og.parse_progress(line.replace("px=-123", "px=abc")))

    def test_stream_ordering_duplicates_stale_and_malformed(self):
        lines = ["RUN_ID=" + RUN_ID]
        start = 1
        lines += [
            bank_select_detail(100),
            bank_select_detail(100),  # duplicate detail
            bank_select_detail(99, 98),  # stale detail
            bank_menu_detail(110),
            progress_line(120),
            progress_line(120),  # duplicate progress
            progress_line(118, 117),  # stale progress
            detail(130).replace("frame=130", "frame=bad"),  # malformed
        ]
        stream = og.stream_gameplay(lines, start)
        self.assertTrue(stream["malformed"])
        kinds = [kind for _index, kind in stream["anomalies"]]
        self.assertIn("detail-stale-or-duplicate", kinds)
        self.assertIn("progress-stale-or-duplicate", kinds)
        self.assertIn("detail-malformed", kinds)
        self.assertEqual([r["frame"] for r in stream["detail"]], [100, 110])
        self.assertEqual([r["frame"] for r in stream["progress"]], [120])
        self.assertEqual(stream["detail"][0]["line_index"], 1)
        self.assertEqual(stream["detail"][1]["line_index"], 4)

    def test_stream_rejects_negative_frame_or_seq_as_malformed(self):
        lines = [
            "RUN_ID=" + RUN_ID,
            detail(-5, -6),
            progress_line(-5, -6),
            detail(10, -1),
            progress_line(10, -1),
        ]
        stream = og.stream_gameplay(lines, 1)
        self.assertTrue(stream["malformed"])
        self.assertEqual(stream["detail"], [])
        self.assertEqual(stream["progress"], [])
        self.assertIsNone(og.parse_detail(detail(-5, -6)))
        self.assertIsNone(og.parse_progress(progress_line(10, -1)))
        kinds = [kind for _index, kind in stream["anomalies"]]
        self.assertIn("detail-malformed", kinds)
        self.assertIn("progress-malformed", kinds)

    def test_stream_ignores_legacy_scene_markers_but_parses_them(self):
        lines = [
            "RUN_ID=" + RUN_ID,
            top.scene(100, src=1, state=3, overlay_state=1, ctrl=1,
                      pwin=1, pdrawn=1),
            bank_select_detail(110),
        ]
        stream = og.stream_gameplay(lines, 1)
        self.assertFalse(stream["malformed"])
        self.assertEqual(len(stream["scene"]), 1)
        self.assertEqual(len(stream["detail"]), 1)
        self.assertEqual(stream["scene"][0]["frame"], 100)


class PredicateTest(unittest.TestCase):
    def test_save_bank_select_and_safety_predicates(self):
        rec = og.parse_detail(bank_select_detail(10))
        self.assertTrue(og.is_bank_select(rec))
        self.assertFalse(og.is_bank_select(dict(rec, msub=1)))
        self.assertFalse(og.is_bank_select(dict(rec, bank=1)))
        self.assertFalse(og.is_bank_select(dict(rec, curlev=1)))
        self.assertFalse(og.is_bank_select(dict(rec, mscreen=2)))
        self.assertFalse(og.is_bank_select(dict(rec, mscreen=4)))
        self.assertFalse(og.is_bank_select(dict(rec, menu0=0)))
        self.assertFalse(og.is_bank_select(dict(rec, mflow=1)))
        self.assertFalse(og.is_bank_select(dict(rec, src=1)))

    def test_zone_and_brief_require_closed_submenu_transition(self):
        # A loading/transition detail can carry mscreen=4 with msub=1 while
        # leaving BANK SELECT; it is not the zone-select menu.
        zone_transition = og.parse_detail(detail(
            30, menu0=1, mscreen=4, level=36, loaded=36, lready=1,
            msub=1, mchoice=0, bank=0, curlev=0))
        self.assertFalse(og.is_zone_select(zone_transition))
        zone_menu = og.parse_detail(detail(
            31, menu0=1, mscreen=4, level=36, loaded=36, lready=1,
            msub=0, mchoice=0, bank=0, curlev=0))
        self.assertTrue(og.is_zone_select(zone_menu))
        brief_transition = og.parse_detail(detail(
            32, menu0=1, mscreen=10, level=1, loaded=1, lready=1,
            msub=1, mchoice=0, bank=0, curlev=0))
        self.assertFalse(og.is_mission_brief(brief_transition))
        brief_menu = og.parse_detail(detail(
            33, menu0=1, mscreen=10, level=1, loaded=1, lready=1,
            msub=0, mchoice=0, bank=0, curlev=0))
        self.assertTrue(og.is_mission_brief(brief_menu))

    def test_bank_menu_select_requires_option_zero_and_bank_zero(self):
        rec = og.parse_detail(bank_menu_detail(20))
        self.assertTrue(og.is_bank_menu_select(rec))
        self.assertFalse(og.is_bank_menu_select(dict(rec, mchoice=1)))
        self.assertFalse(og.is_bank_menu_select(dict(rec, mchoice=2)))
        self.assertFalse(og.is_bank_menu_select(dict(rec, bank=1)))
        self.assertFalse(og.is_bank_menu_select(dict(rec, msub=0)))
        self.assertFalse(og.is_bank_menu_select(dict(rec, mscreen=4)))

    def test_zone_select_and_mission_brief(self):
        zone = og.parse_detail(detail(30, menu0=1, mscreen=4, level=1,
                                      loaded=1, lready=1, bank=0, curlev=0))
        self.assertTrue(og.is_zone_select(zone))
        self.assertFalse(og.is_zone_select(dict(zone, bank=1)))
        self.assertFalse(og.is_zone_select(dict(zone, mscreen=3)))
        self.assertFalse(og.is_zone_select(dict(zone, menu0=0)))
        brief = og.parse_detail(detail(40, menu0=1, mscreen=10, level=1,
                                       bank=0, curlev=0))
        self.assertTrue(og.is_mission_brief(brief))
        self.assertFalse(og.is_mission_brief(dict(brief, level=36)))
        self.assertFalse(og.is_mission_brief(dict(brief, curlev=1)))
        self.assertFalse(og.is_mission_brief(dict(brief, menu0=0)))

    def test_inlevel_mission_brief_requires_level_one_gameplay_state(self):
        rec = og.parse_detail(detail(
            41, menu0=1, mflow=0, mscreen=40, msub=1, mchoice=0, bank=0,
            curlev=0, level=1, loaded=1, lready=1, animals=7, pok=1, pid=31,
            pstate=4, pmove=1, pcan=1, input_mode=0, init=0, progress=0))
        self.assertTrue(og.is_inlevel_mission_brief(rec))
        for field, value in (("src", 1), ("overlay_state", 3), ("menu0", 0),
                             ("mflow", 1), ("mscreen", 10), ("mscreen", 4),
                             ("level", 36), ("loaded", 199), ("lready", 0),
                             ("pok", 0), ("input_mode", 1), ("init", 2)):
            with self.subTest(field=field, value=value):
                self.assertFalse(
                    og.is_inlevel_mission_brief(dict(rec, **{field: value})))

    def test_gameplay_ready_detail_requires_source_backed_level_state(self):
        rec = og.parse_detail(gameplay_ready_detail(50))
        self.assertTrue(og.is_gameplay_ready_detail(rec))
        for field, value in (("src", 1), ("overlay_state", 3), ("menu0", 1),
                             ("mflow", 1), ("input_mode", 1), ("init", 2),
                             ("level", 36), ("loaded", 199), ("lready", 0),
                             ("pok", 0)):
            with self.subTest(field=field, value=value):
                self.assertFalse(
                    og.is_gameplay_ready_detail(dict(rec, **{field: value})))

    def test_gameplay_progress_ready_and_input_predicates(self):
        rec = og.parse_progress(progress_line(1000))
        self.assertTrue(og.is_gameplay_progress_ready(rec))
        for field, value in (("level", 36), ("loaded", 199), ("menu0", 1),
                             ("input_mode", 1), ("init", 2), ("lready", 0),
                             ("pok", 0)):
            with self.subTest(field=field, value=value):
                self.assertFalse(
                    og.is_gameplay_progress_ready(dict(rec, **{field: value})))
        self.assertFalse(og.progress_has_input(rec))
        self.assertTrue(og.progress_has_input(dict(rec, pad=0x1000)))
        self.assertTrue(og.progress_has_input(dict(rec, ga=1)))
        self.assertTrue(og.progress_has_input(dict(rec, gb=1)))
        self.assertTrue(og.progress_has_input(dict(rec, glr=2)))
        self.assertTrue(og.progress_has_input(dict(rec, gdp=4)))
        self.assertTrue(og.progress_has_input(dict(rec, sx=40)))
        self.assertTrue(og.progress_has_input(dict(rec, sy=-40)))
        self.assertFalse(og.progress_stick_response(rec))
        self.assertTrue(og.progress_stick_response(dict(rec, sx=30)))
        self.assertTrue(og.progress_stick_response(dict(rec, sy=-18)))
        self.assertFalse(og.progress_stick_response(dict(rec, sx=5, sy=-5)))
        self.assertFalse(og.progress_a_response(rec))
        self.assertTrue(og.progress_a_response(dict(rec, pad=0x8000)))
        self.assertTrue(og.progress_a_response(dict(rec, ga=1)))

    def test_position_delta_and_response_summary(self):
        ref = og.parse_progress(progress_line(100, px=100, py=20, pz=-50,
                                              phead=64, gtick=500))
        moved = og.parse_progress(progress_line(160, px=130, py=24, pz=-70,
                                                phead=70, gtick=560,
                                                sx=60, sy=40, pad=0x8000,
                                                ga=1))
        delta = og.position_delta(ref, moved)
        self.assertEqual((delta["dx"], delta["dy"], delta["dz"]),
                         (30, 4, -20))
        self.assertEqual(delta["manhattan"], 54)
        self.assertEqual(delta["heading_abs"], 6)
        self.assertTrue(og.stick_response_observed(ref, [moved]))
        self.assertTrue(og.a_response_observed(ref, [moved]))
        self.assertFalse(og.stick_response_observed(ref, [ref]))
        self.assertFalse(og.a_response_observed(ref, [ref]))
        summary = og.summarize_response(ref, [ref, moved])
        self.assertEqual(summary["sampleCount"], 2)
        self.assertEqual(summary["maxManhattan"], 54)
        self.assertTrue(summary["stickSeen"])
        self.assertTrue(summary["aPadSeen"])
        self.assertTrue(summary["aProcessedSeen"])
        self.assertGreater(summary["tickAdvance"], 0)

    def test_save_path_helper(self):
        self.assertEqual(
            og.expected_save_path("m04-s43-gameplay"),
            "/switch/sssv-game/saves/m04-s43-gameplay/default.sav")


if __name__ == "__main__":
    unittest.main()
