"""Console-free tests for the screenshot guard timeout override.

The production observer keeps the default 1.5 s advisory UDP discovery guard.
Bounded in-run intro captures need a lower-latency guard probe for short
scenes (for example the logo pop-in); the positive-reply refusal semantics
must stay unchanged for every timeout.
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hil_switch as hil  # noqa: E402


class CaptureGuardTimeoutTest(unittest.TestCase):
    def test_default_guard_timeout_is_unchanged(self):
        cfg = hil.HilConfig(host="127.0.0.1", token="offline")
        client = hil.SwitchClient(cfg)
        with mock.patch.object(hil, "probe_netloader_udp",
                               return_value={"ready": True, "status": "ready"}) as probe:
            with self.assertRaises(hil.HilError) as ctx:
                client.save_screenshot(force=False)
            self.assertIn("refusing screenshot", str(ctx.exception))
            probe.assert_called_once()
            self.assertEqual(probe.call_args.kwargs.get("timeout"), 1.5)

    def test_explicit_guard_timeout_is_applied_and_still_refuses(self):
        cfg = hil.HilConfig(host="127.0.0.1", token="offline")
        client = hil.SwitchClient(cfg)
        with mock.patch.object(hil, "probe_netloader_udp",
                               return_value={"ready": True, "status": "ready"}) as probe:
            with self.assertRaises(hil.HilError) as ctx:
                client.save_screenshot(force=False, guard_timeout_s=0.125)
            self.assertIn("refusing screenshot", str(ctx.exception))
            probe.assert_called_once()
            self.assertEqual(probe.call_args.kwargs.get("timeout"), 0.125)

    def test_invalid_guard_timeout_rejected(self):
        cfg = hil.HilConfig(host="127.0.0.1", token="offline")
        client = hil.SwitchClient(cfg)
        for bad in (0, -1, 5.0, float("nan"), "1.5"):
            with self.assertRaises(hil.HilError):
                client.save_screenshot(force=False, guard_timeout_s=bad)


if __name__ == "__main__":
    unittest.main()
