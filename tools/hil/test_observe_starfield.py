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
        expected = {
            "frame": 123, "seq": 122, "level": 1, "src": 2, "cmask": 1,
            "camfull": 0x0000, "cambg": 0, "camid": 1, "cmode": 15,
            "cammodeid": 177, "camarea": 1, "ccell": 0, "careaidx": 0,
            "careamode": 210, "camtable": 0, "starinit": 1, "bgarg": 0,
            "dispatch": 1, "producer": 1, "cand": 360, "depthok": 173,
            "ndcok": 173, "phiok": 173, "rectok": 173, "boundok": 81,
            "emitted": 81, "rdepth": 187, "rndc": 0, "rphi": 0, "rrect": 0,
            "rbounds": 92,
        }
        for name, value in expected.items():
            self.assertEqual(rec[name], value, name)
        self.assertEqual(rec["line"], line)

    def test_signed_fields_and_crlf_are_accepted(self):
        rec = osf.parse_starfield(
            make_line(camid=-17, careamode=-1, bgarg=0) + "\r\n")
        self.assertIsNotNone(rec)
        self.assertEqual(rec["camid"], -17)
        self.assertEqual(rec["careamode"], -1)
        self.assertEqual(rec["line"], make_line(camid=-17, careamode=-1, bgarg=0))
        signed = osf.parse_starfield(make_line(camid=-2 ** 31,
                                               cammodeid=2 ** 31 - 1))
        self.assertIsNotNone(signed)
        self.assertEqual(signed["camid"], -2 ** 31)
        self.assertEqual(signed["cammodeid"], 2 ** 31 - 1)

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
        self.assertIsNone(osf.parse_starfield(make_line(bgarg=-1)))
        self.assertIsNone(osf.parse_starfield(make_line(level=0)))
        self.assertIsNone(osf.parse_starfield(make_line(level=33)))
        self.assertIsNone(osf.parse_starfield(
            make_line(camfull=0x001F, cambg=2)))
        self.assertIsNone(osf.parse_starfield(
            make_line().replace("cand=360", "cand=abc")))
        missing = make_line().replace("producer=1 ", "")
        self.assertIsNone(osf.parse_starfield(missing))
        # Gate/emit counter invariants must hold for any emitted marker.
        self.assertIsNone(osf.parse_starfield(make_line(rdepth=186)))
        self.assertIsNone(osf.parse_starfield(make_line(rbounds=91)))
        self.assertIsNone(osf.parse_starfield(make_line(emitted=80)))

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
        clamped = osf.stream_starfield(lines, 0, max_lines=1_000_000)
        self.assertLessEqual(len(clamped["records"]), osf.STARFIELD_MAX_LINES)
        self.assertTrue(clamped["anomalies_truncated"])
        crlf = osf.stream_starfield([make_line() + "\r\n"], 0)
        self.assertEqual(len(crlf["records"]), 1)

    def test_untrusted_numeric_bounds_and_level_contract(self):
        # Python 3.11+ raises ValueError on >4300-digit int conversion; the
        # parser must return None instead of aborting log analysis.
        self.assertIsNone(osf.parse_starfield(make_line(frame="9" * 5000)))
        self.assertIsNone(osf.parse_starfield(make_line(seq="9" * 5000)))
        self.assertIsNone(osf.parse_starfield(make_line(level=0)))
        self.assertIsNone(osf.parse_starfield(make_line(level=33)))
        self.assertIsNone(osf.parse_starfield(make_line(emitted=2 ** 32)))
        self.assertIsNone(osf.parse_starfield(make_line(cand=2 ** 32)))
        self.assertIsNone(osf.parse_starfield(make_line(camid=2 ** 31)))
        self.assertIsNone(osf.parse_starfield(make_line(camid=-2 ** 31 - 1)))
        self.assertIsNone(osf.parse_starfield(make_line(camfull=0x10000)))
        self.assertIsNone(osf.parse_starfield(make_line(cmask=0x1000000)))
        self.assertIsNone(osf.parse_starfield(make_line(seq=2 ** 32)))
        self.assertIsNone(osf.parse_starfield(make_line(dispatch=0)))
        self.assertIsNotNone(osf.parse_starfield(
            make_line(level=32, frame=2 ** 64 - 1, seq=2 ** 32 - 1,
                      camid=-2 ** 31)))

    def test_anomaly_list_is_bounded(self):
        lines = (
            ["SSSV_NATIVE_STARFIELD_PRESENTED broken"] * 700 +
            [make_line(frame=1, seq=0)]
        )
        result = osf.stream_starfield(lines, 0)
        self.assertEqual([r["frame"] for r in result["records"]], [1])
        self.assertLessEqual(len(result["anomalies"]),
                             osf.STARFIELD_MAX_ANOMALIES)
        self.assertTrue(result["malformed"])


if __name__ == "__main__":
    unittest.main()
