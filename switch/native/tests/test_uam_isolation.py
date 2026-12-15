"""Real-object tests for the UAM symbol-isolation audit CLI.

The audit tool inspects the actual build artifacts of the native Switch
candidate:

    python switch/native/tools/audit_uam_isolation.py \
        --build-dir <builddir> [--bin-dir <dir>] [--expect-trace on|off]

It reads uam/uam_all.o, uam/uam_local.o, the linked native ELF and linker map,
prints ``AUDIT isolation result=PASS|FAIL ...`` and exits 0 on PASS, nonzero
on FAIL. It verifies that all private external defined symbols and all private
COMDAT ``.group`` signatures in uam_local.o are prefixed ``uamp_`` (public
``_ZN3uam`` init/compile/shutdown stay unprefixed), that no linked libEGL
group-signature collisions remain, that the UAM DominatorTree vtable slots
+0x10/+0x18 are nonzero and resolve to the intended uamp_ destructors, and
(optionally) that trace markers are present/absent as requested.

The real-object tests are skipped only when the corresponding build directory
under out/ does not exist, so the suite stays runnable on a clean checkout.
"""

import pathlib
import re
import subprocess
import sys
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
TOOL = REPO / "switch" / "native" / "tools" / "audit_uam_isolation.py"
OUT = REPO / "out" / "native"
DRAWTRACE = OUT / "build-m04a-drawtrace"
PRODCHECK = OUT / "build-m04a-drawtrace-prodcheck"
SHADERTRACE = OUT / "build-m04a-shadertrace"

RESULT_FAIL_RE = re.compile(r"^AUDIT isolation result=FAIL\b", re.MULTILINE)
RESULT_PASS_RE = re.compile(r"^AUDIT isolation result=PASS\b", re.MULTILINE)


class UamIsolationAuditTests(unittest.TestCase):
    def _run(self, *args):
        self.assertTrue(TOOL.is_file(), f"audit tool missing: {TOOL}")
        return subprocess.run(
            [sys.executable, str(TOOL), *args],
            cwd=str(REPO),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=600,
        )

    def test_cli_help_lists_required_options(self):
        proc = self._run("--help")
        output = proc.stdout + proc.stderr
        self.assertEqual(proc.returncode, 0, output)
        for option in ("--build-dir", "--bin-dir", "--expect-trace"):
            self.assertIn(option, proc.stdout)

    @unittest.skipUnless(
        DRAWTRACE.is_dir(),
        "requires real build out/native/build-m04a-drawtrace",
    )
    def test_drawtrace_baseline_fails_isolation_audit(self):
        proc = self._run(
            "--build-dir", str(DRAWTRACE),
            "--expect-trace", "on",
        )
        output = proc.stdout + proc.stderr
        self.assertNotEqual(proc.returncode, 0, output)
        self.assertRegex(proc.stdout, RESULT_FAIL_RE, output)

    @unittest.skipUnless(
        PRODCHECK.is_dir(),
        "requires real build out/native/build-m04a-drawtrace-prodcheck",
    )
    def test_prodcheck_baseline_fails_with_trace_off(self):
        proc = self._run(
            "--build-dir", str(PRODCHECK),
            "--expect-trace", "off",
        )
        output = proc.stdout + proc.stderr
        self.assertNotEqual(proc.returncode, 0, output)
        self.assertRegex(proc.stdout, RESULT_FAIL_RE, output)

    @unittest.skipUnless(
        SHADERTRACE.is_dir(),
        "requires real build out/native/build-m04a-shadertrace",
    )
    def test_shadertrace_candidate_passes_with_trace_on(self):
        proc = self._run(
            "--build-dir", str(SHADERTRACE),
            "--expect-trace", "on",
        )
        output = proc.stdout + proc.stderr
        self.assertEqual(proc.returncode, 0, output)
        self.assertRegex(proc.stdout, RESULT_PASS_RE, output)


if __name__ == "__main__":
    unittest.main()
