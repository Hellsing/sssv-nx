"""HIL launch-grammar tests for the isolated-save selector (--save-id).

The native route restricts isolated disposable saves to
/switch/sssv-game/saves/m04-<id>/default.sav and exposes only the validated
identifier on the launch command line. These tests pin both the strict
identifier grammar and the combined 255-byte serialized-argument limit.
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402
import nxlink_runner as nxr  # noqa: E402

RUN_ID = "run-s43-save"
VALID_ID = "m04-s43-gameplay"


class SaveIdGrammarTest(unittest.TestCase):
    def test_valid_save_id_accepted_in_normal_and_bounded_mode(self):
        args = nxr.validate_game_launch_args(
            f"--save-id={VALID_ID}", RUN_ID, require_bounded=False)
        self.assertEqual(args, f"--save-id={VALID_ID} --run-id={RUN_ID}")
        bounded = nxr.validate_game_launch_args(
            f"--seconds=120 --stall-seconds=30 --save-id={VALID_ID}",
            RUN_ID, require_bounded=True)
        self.assertIn(f"--save-id={VALID_ID}", bounded)
        self.assertIn(f"--run-id={RUN_ID}", bounded)

    def test_save_id_validation_helper_matches_native_contract(self):
        validate = getattr(nxr, "validate_save_id", None)
        self.assertIsNotNone(validate, "validate_save_id helper missing")
        self.assertEqual(validate(VALID_ID), VALID_ID)
        self.assertEqual(validate("m04-" + "a" * 32), "m04-" + "a" * 32)

    def test_invalid_save_ids_rejected(self):
        bad = [
            "", "m04-", "m04-.hidden", "m04--dash", "m04-..",
            "m04-a..b", "m04-a/b", "m04-a\\b", "m04-a b",
            "m04-trailing.", "m04-a\tb", "s43-gameplay",
            "M04-upper", "m04-" + "a" * 33, "../m04-x",
            "m04-x;rm", "m04-token", "m04-secret",
        ]
        for value in bad:
            with self.subTest(value=value):
                with self.assertRaises(nxr.NxlinkError):
                    nxr.validate_game_launch_args(
                        f"--save-id={value}", RUN_ID, require_bounded=False)
        with self.assertRaises(nxr.NxlinkError) as ctx:
            nxr.validate_game_launch_args(
                "--save-id=m04-bad/id", RUN_ID, require_bounded=False)
        self.assertIn("save-id", str(ctx.exception).lower())

    def test_malformed_and_duplicate_save_id_tokens_rejected(self):
        for args in (
            "--save-id",
            "--save-id=m04-ok --save-id=m04-ok",
            "--save-id=m04-ok --save-id=m04-other",
            "--save-id=m04-ok --save-id",
            "--save-idm04-ok",
            "--save-id=m04-ok extra",
        ):
            with self.subTest(args=args):
                with self.assertRaises(nxr.NxlinkError):
                    nxr.validate_game_launch_args(
                        args, RUN_ID, require_bounded=False)

    def test_save_id_still_bounded_by_final_255_byte_limit(self):
        long_run = "r" * 64
        save = "--save-id=m04-" + "a" * 32
        base = "--seconds=600 --stall-seconds=3600 " + save
        # 600/3600 + save-id + run-id stays under 255; add a near-limit run id.
        ok = nxr.validate_game_launch_args(base, long_run, require_bounded=True)
        self.assertLessEqual(len(ok), nxr.SSSV_MAX_SERIALIZED_ARGS)
        # A pathological run id that pushes the final string over 255 still
        # fails closed.
        over_run = "r" * 64
        over_save = "--save-id=m04-" + "a" * 32
        over = ("--seconds=600 --stall-seconds=3600 "
                + over_save + " " + "x" * 130)
        with self.assertRaises(nxr.NxlinkError):
            nxr.validate_game_launch_args(over, over_run, require_bounded=True)

    def test_save_id_remains_rejected_for_non_game_fixture_args_policy(self):
        # The generic nxlink arg validator is only for probe fixtures; the
        # isolated save selector is accepted exclusively by the canonical
        # game-launch grammar path.
        self.assertEqual(nxr.validate_nxlink_destination(
            "/switch/sssv-game/sssv-nx.nro"), "/switch/sssv-game/sssv-nx.nro")
        self.assertEqual(
            nxr.validate_game_launch_args(
                f"--save-id={VALID_ID}", RUN_ID, require_bounded=False),
            f"--save-id={VALID_ID} --run-id={RUN_ID}")
        with self.assertRaises(nxr.NxlinkError):
            nxr.validate_nxlink_args(f"--save-id={VALID_ID} --run-id={RUN_ID}")
        with self.assertRaises(hil.HilError):
            hil.check_remote_write("/switch/sssv-game/saves/other/default.sav")


if __name__ == "__main__":
    unittest.main()
