"""Single-NRO and canonical /switch/sssv-game/ deployment policy tests.

Console-free: pins the active deployment contract shared by the native path
header, HIL allowlists, nxlink destination validation and the production,
trademark and ROM-upload entry points.
"""

from __future__ import annotations

import hashlib
import re
import tempfile
import unittest
from argparse import Namespace
from pathlib import Path
from unittest import mock

import hil_switch as hil
import nxlink_runner as nxr
import production_run as pr
import trademark_run as tr
import upload_game_data as ugd

REPO = Path(__file__).resolve().parents[2]
PATHS_HEADER = REPO / "switch" / "native" / "src" / "sssvnx_paths.h"


class CanonicalPathsTest(unittest.TestCase):
    def test_native_header_matches_hil_constants(self):
        text = PATHS_HEADER.read_text(encoding="utf-8")
        macros = dict(re.findall(r'#define\s+(SSSVNX_[A-Z0-9_]+)\s+"([^"]+)"', text))
        self.assertEqual(macros["SSSVNX_GAME_ROOT"], hil.GAME_ROOT.rstrip("/"))
        self.assertEqual(macros["SSSVNX_GAME_NRO_PATH"], hil.GAME_NRO_PATH)
        self.assertEqual(macros["SSSVNX_GAME_ROM_PATH"], "sdmc:" + hil.GAME_ROM_PATH)
        self.assertEqual(macros["SSSVNX_DIAG_LOG_PATH"], hil.GAME_DIAG_PATH)
        self.assertEqual(macros["SSSVNX_BOOT_LOG_PATH"], hil.GAME_BOOT_LOG_PATH)
        self.assertEqual(macros["SSSVNX_SNAPSHOT_LOG_PATH"], hil.GAME_SNAPSHOT_LOG_PATH)

    def test_deployment_entry_points_share_canonical_constants(self):
        self.assertEqual(pr.DEFAULT_REMOTE, "/switch/sssv-game/sssv-nx.nro")
        self.assertEqual(pr.DEFAULT_LOG_PATH, "/switch/sssv-game/native-diag.log")
        self.assertEqual(tr.REMOTE_PATH, "/switch/sssv-game/sssv-nx.nro")
        self.assertEqual(tr.LOG_PATH, "/switch/sssv-game/native-diag.log")
        self.assertTrue(tr.LOCAL_NRO.endswith("/sssv-nx.nro"))
        self.assertEqual(ugd.REMOTE, "/switch/sssv-game/rom.z64")
        self.assertEqual(
            set(nxr.DIAGNOSTIC_EVIDENCE_PATHS),
            {"/switch/sssv-game/native-boot.log",
             "/switch/sssv-game/native-diag.log",
             "/switch/sssv-game/native-snapshot.log"})
        self.assertEqual(
            nxr.DIAGNOSTIC_CAPTURE_MAX_BYTES,
            {"/switch/sssv-game/native-snapshot.log": 3300000})

    def test_old_root_absent_from_active_hil_sources(self):
        for name in ("hil_switch.py", "nxlink_runner.py", "production_run.py",
                     "trademark_run.py", "upload_game_data.py"):
            text = (Path(__file__).resolve().parent / name).read_text(encoding="utf-8")
            self.assertNotIn("/switch/sssvnx-game", text, name)


class NxlinkDestinationPolicyTest(unittest.TestCase):
    def test_canonical_game_nro_and_fixtures_only(self):
        self.assertEqual(
            nxr.validate_nxlink_destination("/switch/sssv-game/sssv-nx.nro"),
            "/switch/sssv-game/sssv-nx.nro")
        self.assertEqual(
            nxr.destination_root("/switch/sssv-game/sssv-nx.nro"),
            "/switch/sssv-game/")
        # Probe fixtures keep their own workspace folders.
        self.assertEqual(
            nxr.validate_nxlink_destination("/switch/sssvnx-hil/reboot.nro"),
            "/switch/sssvnx-hil/reboot.nro")
        self.assertEqual(
            nxr.destination_root("/switch/sssvnx-hil/reboot.nro"),
            "/switch/sssvnx-hil/")

    def test_alternate_game_nro_names_and_old_root_rejected(self):
        for bad in (
            "/switch/sssv-game/sssv-nx-2.nro",
            "/switch/sssv-game/sssvnx-native.nro",
            "/switch/sssv-game/production.nro",
            "/switch/sssv-game/sssv-nx-alt.nro",
            "/switch/sssv-game/sssv-nx.bin",
            "/switch/sssv-game/../sssv-game/sssv-nx.nro",
            "/switch/sssvnx-game/sssv-nx.nro",
            "/switch/sssvnx-game/sssvnx-native.nro",
            "/switch/sssvnx-hil/../sssv-game/sssv-nx.nro",
            "/switch/sssv-game/SSSVNX-NATIVE.NRO",
            "/switch/other/sssv-nx.nro",
        ):
            with self.subTest(bad=bad):
                with self.assertRaises(nxr.NxlinkError) as caught:
                    nxr.validate_nxlink_destination(bad)
                self.assertEqual(caught.exception.category, "invalid_destination")

    def test_require_destination_root_does_not_list_game_folder(self):
        client = mock.Mock()
        self.assertEqual(
            nxr.require_destination_root(
                client, "/switch/sssv-game/sssv-nx.nro"),
            "/switch/sssv-game/")
        client.list_dir.assert_not_called()


class ProductionRunCanonicalOnlyTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.repo = self.root / "repo"
        self.runs = self.root / "runs"
        self.repo.mkdir()
        self.runs.mkdir()
        self.nro = self.repo / "sssv-nx.nro"
        self.nro.write_bytes(b"fake-nro-bytes")
        self.sha = hashlib.sha256(self.nro.read_bytes()).hexdigest().upper()

    def tearDown(self):
        self.tmp.cleanup()

    def args(self, **overrides):
        base = dict(
            nro="sssv-nx.nro", expected_sha256=self.sha,
            remote="/switch/sssv-game/sssv-nx.nro",
            args="--seconds=120 --stall-seconds=30",
            log_path="/switch/sssv-game/native-diag.log",
            timeout=150, run_id="nxlink-policy-run")
        base.update(overrides)
        return Namespace(**base)

    def validate(self, **overrides):
        with mock.patch.object(pr.hil, "REPO_ROOT", self.repo), \
                mock.patch.object(pr.hil, "RUNS_DIR", self.runs):
            return pr.validate_inputs(self.args(**overrides))

    def test_accepts_canonical_and_rejects_alternates(self):
        valid = self.validate()
        self.assertEqual(valid["remote"], "/switch/sssv-game/sssv-nx.nro")
        self.assertEqual(valid["log_path"], "/switch/sssv-game/native-diag.log")
        for bad in (
            "/switch/sssv-game/sssv-nx-alt.nro",
            "/switch/sssvnx-hil/sssvnx-native-production.nro",
            "/switch/sssvnx-game/sssv-nx.nro",
            "/switch/sssv-game/sssvnx-native.nro",
        ):
            with self.subTest(remote=bad):
                with self.assertRaises(hil.HilError):
                    self.validate(remote=bad)
        for bad_log in (
            "/switch/sssvnx-game/native-diag.log",
            "/switch/sssv-game/other.log",
        ):
            with self.subTest(log=bad_log):
                with self.assertRaises(hil.HilError):
                    self.validate(log_path=bad_log)


class SaveAndRomProtectionTest(unittest.TestCase):
    def test_native_and_legacy_saves_are_read_only_and_not_readable(self):
        for save in (
            "/switch/sssv-game/default.sav",
            "/switch/sssv-game/DEFAULT.SAV",
            "/switch/sssv-game/default.sav.",
            "/switch/sssv-game/saves/sssv.n64.us.1.0.bin",
            "/switch/sssv-game/SAVES/SSSV.N64.US.1.0.BIN",
            "/switch/sssv-game/saves/unrelated/data.bin",
        ):
            with self.subTest(save=save):
                with self.assertRaises(hil.HilError):
                    hil.check_remote_write(save)
        for unreadable in (
            "/switch/sssv-game/default.sav",
            "/switch/sssv-game/DEFAULT.SAV",
            "/switch/sssv-game/rom.z64",
            "/switch/sssv-game/saves/sssv.n64.us.1.0.bin",
        ):
            with self.subTest(unreadable=unreadable):
                with self.assertRaises(hil.HilError):
                    hil.check_remote_read(unreadable)


if __name__ == "__main__":
    unittest.main()
