#!/usr/bin/env python3
"""Build and run the intro news-image cache invalidation host regression.

Stages a fresh pinned source tree and compiles:
  * intro_news_cache_producer.c: real C fixture against staged 2.0I GBI
    headers with production sssvnx_gbi_compat.h force-included,
  * gfx_token.c (real token registry, fake switch.h), run_state.c,
  * gfx_translate.cpp (production translator),
  * intro_news_cache_host_test.cpp (real cache core + range checks).

Pass --legacy-producer to compile the old exact-address-only encoding as a
controlled RED producer control and require it to report failures.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
PIN = REPO.parent / "sssv-native" / "sssv"
LUS = REPO.parent / "sssv-native" / "libultraship-nx-fork"
EXPECTED_CHECKS = 16
EXPECTED_LEGACY_FAILURES = 6
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def _read_pins() -> tuple[str, str]:
    text = (REPO / "switch" / "native" / "pins.cmake").read_text(encoding="utf-8")
    sssv = re.search(r'set\(SSSVNX_SSSV_PIN "([0-9a-f]{40})"', text)
    lus = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', text)
    if not sssv or not lus:
        raise SystemExit("SSSVNX_SSSV_PIN/SSSVNX_LUS_PIN missing from pins.cmake")
    return sssv.group(1), lus.group(1)


PIN_COMMIT, LUS_PIN = _read_pins()


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def run_batch(build: Path, lines: list[str]) -> int:
    batch = build / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="utf-8", errors="replace",
                          timeout=180)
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
    status = subprocess.run(
        ["git", "-C", str(path), "status", "--porcelain", "--untracked-files=all"],
        capture_output=True, text=True, timeout=30)
    if status.returncode != 0 or status.stdout.strip():
        raise SystemExit("%s checkout has untracked or modified files" % label)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--lus", default=str(LUS))
    parser.add_argument("--legacy-producer", action="store_true")
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    lus = Path(args.lus).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing")
    if not (lus / "include" / "fast" / "texture_cache.h").is_file():
        raise SystemExit("pinned libultraship checkout missing texture cache core")
    if not Path(VCVARS).is_file():
        raise SystemExit("vcvars64.bat not found: " + VCVARS)
    git_head_and_clean(sssv, PIN_COMMIT, "pinned sssv")
    git_head_and_clean(lus, LUS_PIN, "pinned libultraship")

    root = (REPO / "out" / "native" / "tests" / "intro_news_cache_host" /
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
    staged_overlay = stage / "src.us" / "overlay1_6384F0.c"
    if not staged_overlay.is_file():
        raise SystemExit("fresh stage missing overlay1_6384F0.c")
    if staged_overlay.read_text(encoding="utf-8", errors="replace").count(
            "sssvnx_gfx_invalidate_tex_cache_range(") != 6:
        raise SystemExit(
            "fresh stage does not contain six intro range invalidations "
            "(five broadcast images plus title logo)")

    obj = root / "obj"
    obj.mkdir()
    producer_obj = obj / "intro_news_cache_producer.obj"
    token_obj = obj / "gfx_token.obj"
    run_state_obj = obj / "run_state.obj"
    translate_obj = obj / "gfx_translate.obj"
    test_obj = obj / "intro_news_cache_host_test.obj"
    exe = root / "intro_news_cache_host_test.exe"
    legacy = args.legacy_producer

    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    producer_cmd = [
        "cl", "/nologo", "/c", "/Gy", "/std:c17", "/wd4311",
        "/D_CRT_FUNCTIONS_REQUIRED=0", "/D__SWITCH__", "/D_LANGUAGE_C",
        "/D_FINALROM", "/DF3DEX_GBI", "/DWIN32", "/DSSSV", "/DVERSION_US",
        "/DNON_MATCHING", "/DAVOID_UB",
    ]
    if legacy:
        producer_cmd.append("/DSSSVNX_TEST_LEGACY_PRODUCER")
    producer_cmd += [
        "/I", q(stage / "include" / "2.0I"),
        "/I", q(stage / "include" / "2.0I" / "PR"),
        "/I", q(COMPAT), "/I", q(SRC), "/I", q(stage / "include"),
        "/I", q(TESTS),
        "/FI", q(COMPAT / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
        "/FI", q(COMPAT / "sssvnx_gbi_compat.h"),
        "/Fo:" + q(producer_obj), q(TESTS / "intro_news_cache_producer.c"),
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
    test_cmd = [
        "cl", "/nologo", "/c", "/Gy", "/std:c++20", "/EHsc", "/W4", "/wd4310",
        "/I", q(SRC), "/I", q(TESTS), "/I", q(COMPAT),
        "/I", q(stage / "include"), "/I", q(lus / "include"),
    ]
    if legacy:
        test_cmd.append("/DSSSVNX_TEST_LEGACY_PRODUCER")
    test_cmd += [
        "/Fo:" + q(test_obj), q(TESTS / "intro_news_cache_host_test.cpp"),
    ]
    lines.append(" ".join(test_cmd))
    lines.append("if errorlevel 1 exit /b 1")
    lines.append(" ".join([
        "cl", "/nologo", "/Fe:" + q(exe), q(producer_obj), q(test_obj),
        q(translate_obj), q(token_obj), q(run_state_obj), "/link", "/OPT:REF"]))
    lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")

    code = run_batch(root, lines)
    if code != 0:
        return code
    run = subprocess.run([str(exe)], cwd=str(REPO),
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, encoding="utf-8", errors="replace",
                         timeout=120)
    print(run.stdout, end="")
    match = re.search(r"^RESULT: (PASS|FAIL) checks=(\d+) failures=(\d+)$",
                      run.stdout, re.MULTILINE)
    if match is None:
        print("FAIL: missing RESULT line")
        return 1
    checks = int(match.group(2))
    failures = int(match.group(3))
    if legacy:
        if (run.returncode == 1 and match.group(1) == "FAIL" and
                checks == EXPECTED_CHECKS and
                failures == EXPECTED_LEGACY_FAILURES):
            print("LEGACY_PRODUCER_CONTROL: detected failures=%d checks=%d" %
                  (failures, checks))
            return 0
        print("FAIL: legacy producer control did not report expected failures")
        return 1
    if (run.returncode != 0 or match.group(1) != "PASS" or
            checks != EXPECTED_CHECKS or failures != 0):
        print("FAIL: regression did not report RESULT: PASS checks=%d "
              "failures=0" % EXPECTED_CHECKS)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
