#!/usr/bin/env python3
"""Tests for the Session 53 read-only starfield/camera marker parser."""

from __future__ import annotations

import unittest

import observe_starfield as osf


def make_line(**overrides) -> str:
    values = {
        "frame": 123, "seq": 122, "level": 1, "src": 2, "cmask": 1,
        "camfull": 0x0000, "cambg": 0, "camid": 1, "cmode": 15,
        "cammodeid": 177, "camarea": 1, "ccell": 0, "careaidx": 0,
        "careamode": 210, "camtable": 0, "starinit": 1, "bgarg": 0,
        "dispatch": 1, "producer": 1, "cand": 360, "depthok": 173,
        "ndcok": 173, "phiok": 173, "rectok": 173, "boundok": 81,
        "emitted": 81, "rdepth": 187, "rndc": 0, "rphi": 0, "rrect": 0,
        "rbounds": 92,
    }
    values.update(overrides)
    body = " ".join(f"{name}={value}" for name, value in values.items())
    return f"SSSV_NATIVE_STARFIELD_PRESENTED {body}"


class StarfieldParserTest(unittest.TestCase):
    def test_valid_line_parses_all_fields(self):
        line = make_line()
        rec = osf.parse_starfield(line)
        self.assertIsNotNone(rec)
        self.assertEqual(rec["frame"], 123)
        self.assertEqual(rec["camfull"], 0)
        self.assertEqual(rec["cambg"], 0)
        self.assertEqual(rec["emitted"], 81)
        self.assertEqual(rec["line"], line)

    def test_all_four_background_modes_parse(self):
        for mode, mask in ((0, 0x001F), (1, 0x005F), (2, 0x009F), (3, 0x00DF)):
            rec = osf.parse_starfield(
                make_line(camfull=mask, cambg=mode, bgarg=mode))
            self.assertIsNotNone(rec)
            self.assertEqual(rec["cambg"], mode)
            self.assertEqual(rec["bgarg"], mode)
            self.assertEqual((rec["camfull"] & 0xC0) >> 6, mode)

    def test_malformed_lines_are_rejected(self):
        self.assertIsNone(osf.parse_starfield("SSSV_NATIVE_STARFIELD_PRESENTED"))
        self.assertIsNone(osf.parse_starfield(make_line() + " extra"))
        self.assertIsNone(osf.parse_starfield(make_line(frame=0)))
        self.assertIsNone(osf.parse_starfield(make_line(emitted=-1)))
        self.assertIsNone(osf.parse_starfield(make_line(cambg=4)))
        self.assertIsNone(osf.parse_starfield(make_line(bgarg=4)))
        self.assertIsNone(osf.parse_starfield(
            make_line().replace("cand=360", "cand=abc")))
        missing = make_line().replace("producer=1 ", "")
        self.assertIsNone(osf.parse_starfield(missing))

    def test_stream_tracks_changes_and_negative_controls(self):
        lines = [
            "noise",
            make_line(frame=10, seq=9),
            make_line(frame=10, seq=9),       # duplicate anomaly
            make_line(frame=9, seq=8),        # stale anomaly
            "SSSV_NATIVE_STARFIELD_PRESENTED broken",
            make_line(frame=11, seq=10, camfull=0x80, cambg=2, bgarg=2),
        ]
        result = osf.stream_starfield(lines, 0)
        self.assertEqual([r["frame"] for r in result["records"]], [10, 11])
        self.assertTrue(result["malformed"])
        codes = [code for _idx, code in result["anomalies"]]
        self.assertIn("starfield-stale-or-duplicate", codes)
        self.assertIn("starfield-malformed", codes)

    def test_stream_is_bounded(self):
        lines = [make_line(frame=i, seq=i - 1) for i in range(1, 600)]
        result = osf.stream_starfield(lines, 0)
        self.assertLessEqual(len(result["records"]), osf.STARFIELD_MAX_LINES)
        codes = [code for _idx, code in result["anomalies"]]
        self.assertIn("starfield-cap-exceeded", codes)


if __name__ == "__main__":
    unittest.main()
