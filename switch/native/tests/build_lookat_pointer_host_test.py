#!/usr/bin/env python3
"""Build and run the LookAt producer-to-consumer pointer regression.

Stages a fresh pinned source tree, then compiles:
  * lookat_pointer_producer.c: C fixture against the staged 2.0I GBI headers
    with the production sssvnx_gbi_compat.h force-included (actual
    gSPLookAtX/Y and SSSVNX_GFX_ADDR macros),
  * switch/native/src/gfx_token.c (real token registry, fake switch.h),
  * switch/native/src/run_state.c,
  * switch/native/src/gfx_translate.cpp (production translator),
  * lookat_pointer_path_test.cpp (host checks + legacy masked control).

All build products stay under out/native/tests/lookat_pointer_host.
Pass --legacy-producer to compile the corrected fixture path as the historical
masked producer and verify that the regression fails cleanly (RED control).
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
PIN = REPO.parent / "sssv-native" / "sssv"
LUS = REPO.parent / "sssv-native" / "libultraship-nx-fork"
PIN_COMMIT = sssv_pin(REPO)
def _read_lus_pin() -> str:
    text = (REPO / "switch" / "native" / "pins.cmake").read_text(encoding="utf-8")
    match = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', text)
    if not match:
        raise SystemExit("SSSVNX_LUS_PIN missing from pins.cmake")
    return match.group(1)


LUS_PIN = _read_lus_pin()
EXPECTED_CHECKS = 48
EXPECTED_LEGACY_FAILURES = 15
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def run_batch(build: Path, lines: list[str]) -> int:
    batch = build / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    try:
        proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace",
                              timeout=180)
    except subprocess.TimeoutExpired as exc:
        print(exc.stdout or "")
        print("compile timed out")
        return 1
    if proc.stdout:
        print(proc.stdout, end="")
    return proc.returncode


def git_head_and_clean(path: Path, expected: str, label: str) -> None:
    head = subprocess.run(["git", "-C", str(path), "rev-parse", "HEAD"],
                          capture_output=True, text=True, timeout=30)
    if head.returncode != 0 or head.stdout.strip() != expected:
        raise SystemExit("%s checkout is not at %s" % (label, expected))
    diff = subprocess.run(["git", "-C", str(path), "diff",
                           "--ignore-cr-at-eol", "--quiet"], timeout=30)
    if diff.returncode != 0:
        raise SystemExit("%s checkout has tracked modifications" % label)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--lus", default=str(LUS))
    parser.add_argument("--legacy-producer", action="store_true",
                        help="compile the corrected fixture path as the "
                             "historical masked producer and expect FAIL")
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    lus = Path(args.lus).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing")
    if not (lus / "include" / "fast" / "f3dex.h").is_file():
        raise SystemExit("pinned libultraship checkout missing")
    if not Path(VCVARS).is_file():
        raise SystemExit("vcvars64.bat not found: " + VCVARS)
    git_head_and_clean(sssv, PIN_COMMIT, "pinned sssv")
    git_head_and_clean(lus, LUS_PIN, "pinned libultraship")

    root = (REPO / "out" / "native" / "tests" / "lookat_pointer_host" /
            ("legacy" if args.legacy_producer else "positive"))
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)
    stage = root / "stage"

    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO), "--overlay2-linked"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        timeout=180)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    hilites = stage / "src.us" / "sssv" / "hilites.c"
    tortoise_h = stage / "src.us" / "sssv" / "animals" / "tortoise.h"
    if not hilites.is_file() or not tortoise_h.is_file():
        raise SystemExit("fresh stage missing staged hilites.c or tortoise.h")
    hilites_text = hilites.read_text(encoding="utf-8", errors="replace")
    expected_x = (
        "gSPLookAtX(gOpaqueDL++, &gDisplayListContext->lookAts"
        "[gDisplayListContext->usedHilites].l[0]);")
    expected_y = (
        "gSPLookAtY(gOpaqueDL++, &gDisplayListContext->lookAts"
        "[gDisplayListContext->usedHilites].l[1]);")
    if ("0x1FFFFFFF" in hilites_text or
            hilites_text.count("gSPLookAtX(") != 1 or
            hilites_text.count("gSPLookAtY(") != 1 or
            expected_x not in hilites_text or
            expected_y not in hilites_text):
        raise SystemExit("fresh stage hilites.c is not the corrected transform")

    obj = root / "obj"
    obj.mkdir()
    producer_obj = obj / "lookat_pointer_producer.obj"
    token_obj = obj / "gfx_token.obj"
    run_state_obj = obj / "run_state.obj"
    translate_obj = obj / "gfx_translate.obj"
    test_obj = obj / "lookat_pointer_path_test.obj"
    exe = root / "lookat_pointer_path_test.exe"

    lines = ["@echo off", 'call "%s" >nul' % VCVARS]

    producer_cmd = [
        "cl", "/nologo", "/c", "/Gy", "/std:c17", "/wd4311",
        "/D_CRT_FUNCTIONS_REQUIRED=0", "/D__SWITCH__", "/D_LANGUAGE_C",
        "/D_FINALROM", "/DF3DEX_GBI", "/DWIN32", "/DSSSV", "/DVERSION_US",
        "/DNON_MATCHING", "/DAVOID_UB",
    ]
    if args.legacy_producer:
        producer_cmd.append("/DSSSVNX_TEST_LEGACY_PRODUCER=1")
    producer_cmd += [
        "/I", q(stage / "include" / "2.0I"),
        "/I", q(stage / "include" / "2.0I" / "PR"),
        "/I", q(COMPAT), "/I", q(SRC), "/I", q(stage / "include"),
        "/FI", q(COMPAT / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
        "/FI", q(COMPAT / "sssvnx_gbi_compat.h"),
        "/Fo:" + q(producer_obj), q(TESTS / "lookat_pointer_producer.c"),
    ]
    lines.append(" ".join(producer_cmd))
    lines.append("if errorlevel 1 exit /b 1")

    lines.append(" ".join([
        "cl", "/nologo", "/c", "/Gy", "/std:c17",
        "/I", q(TESTS / "fake_switch"), "/I", q(COMPAT), "/I", q(SRC),
        "/Fo:" + q(token_obj), q(SRC / "gfx_token.c")]))
    lines.append("if errorlevel 1 exit /b 1")

    lines.append(" ".join([
        "cl", "/nologo", "/c", "/Gy", "/std:c17",
        "/I", q(SRC), "/Fo:" + q(run_state_obj), q(SRC / "run_state.c")]))
    lines.append("if errorlevel 1 exit /b 1")

    lines.append(" ".join([
        "cl", "/nologo", "/c", "/Gy", "/std:c++17", "/EHsc", "/W4",
        "/I", q(SRC), "/I", q(stage / "include"), "/I", q(lus / "include"),
        "/Fo:" + q(translate_obj), q(SRC / "gfx_translate.cpp")]))
    lines.append("if errorlevel 1 exit /b 1")

    lines.append(" ".join([
        "cl", "/nologo", "/c", "/Gy", "/std:c++17", "/EHsc", "/W4", "/wd4310",
        "/I", q(SRC), "/I", q(TESTS), "/I", q(COMPAT),
        "/I", q(stage / "include"), "/I", q(lus / "include"),
        "/Fo:" + q(test_obj), q(TESTS / "lookat_pointer_path_test.cpp")]))
    lines.append("if errorlevel 1 exit /b 1")

    lines.append(" ".join([
        "cl", "/nologo", "/Fe:" + q(exe), q(producer_obj), q(test_obj),
        q(translate_obj), q(token_obj), q(run_state_obj), "/link", "/OPT:REF"]))
    lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")

    code = run_batch(root, lines)
    if code != 0:
        return code

    try:
        run = subprocess.run([str(exe)], cwd=str(REPO),
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True, encoding="utf-8", errors="replace",
                             timeout=120)
    except subprocess.TimeoutExpired:
        print("test execution timed out")
        return 1
    print(run.stdout, end="")
    match = re.search(r"^RESULT: (PASS|FAIL) checks=(\d+) failures=(\d+)$",
                      run.stdout, re.MULTILINE)
    if args.legacy_producer:
        if (run.returncode == 1 and match is not None and
                match.group(1) == "FAIL" and
                int(match.group(2)) == EXPECTED_CHECKS and
                int(match.group(3)) == EXPECTED_LEGACY_FAILURES):
            print("LEGACY_PRODUCER_CONTROL: detected failures=%s checks=%s" %
                  (match.group(3), match.group(2)))
            return 0
        print("FAIL: legacy producer control did not report "
              "RESULT: FAIL checks=%d failures=%d" %
              (EXPECTED_CHECKS, EXPECTED_LEGACY_FAILURES))
        return 1
    if (run.returncode != 0 or match is None or match.group(1) != "PASS" or
            int(match.group(2)) != EXPECTED_CHECKS or
            int(match.group(3)) != 0):
        print("FAIL: regression did not report RESULT: PASS "
              "checks=%d failures=0" % EXPECTED_CHECKS)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
