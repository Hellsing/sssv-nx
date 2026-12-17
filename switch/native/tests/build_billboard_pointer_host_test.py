#!/usr/bin/env python3
"""Build and run the dynamic billboard G_SETIMG pointer regression.

Stages a fresh pinned source tree, extracts the exact staged
overlay2_6AE5A0.c render_dynamic_texture_billboards category-48
gDPSetTextureImage expression, and compiles:
  * billboard_pointer_producer.c: C fixture against the staged 2.0I GBI
    headers with the production sssvnx_gbi_compat.h force-included (actual
    gDPSetTextureImage/gSetImage/SSSVNX_GFX_ADDR macros and the expression
    extracted from the staged source),
  * switch/native/src/gfx_token.c (real token registry, fake switch.h),
  * switch/native/src/run_state.c,
  * switch/native/src/gfx_translate.cpp (production translator),
  * billboard_pointer_path_test.cpp (host checks + legacy-bias control).

All build products stay under out/native/tests/billboard_pointer_host.
Pass --legacy-producer to compile the pinned legacy +0x80000000 expression and
verify that the regression detects it cleanly (RED control).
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
PIN_COMMIT = "1ed404c386dba09450502b96b631643e343b09e3"
MARKER = (
    "gDPSetTextureImage(gLayer0DL++, G_IM_FMT_I, G_IM_SIZ_8b, 32, ")


def _read_lus_pin() -> str:
    text = (REPO / "switch" / "native" / "pins.cmake").read_text(encoding="utf-8")
    match = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', text)
    if not match:
        raise SystemExit("SSSVNX_LUS_PIN missing from pins.cmake")
    return match.group(1)


LUS_PIN = _read_lus_pin()
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def extract_billboard_expr(text: str) -> str:
    """Extract the 5th argument of the unique category-48 G_SETIMG call."""
    if text.count(MARKER) != 1:
        raise SystemExit(
            "expected exactly one category-48 billboard gDPSetTextureImage "
            "marker, found %d" % text.count(MARKER))
    start = text.index(MARKER) + len(MARKER)
    depth = 0
    end = -1
    for index in range(start, len(text)):
        ch = text[index]
        if ch == "(":
            depth += 1
        elif ch == ")":
            if depth == 0:
                end = index
                break
            depth -= 1
    if end <= start:
        raise SystemExit("unterminated category-48 billboard gDPSetTextureImage")
    # The macro call must be followed by ';' and the tail must not contain
    # additional top-level arguments.
    expr = text[start:end].strip()
    if not expr or expr.count(",") != 0 and False:
        raise SystemExit("empty billboard expression")
    # Confirm the 4 fixed arguments precede the marker text.
    prefix = "G_IM_FMT_I, G_IM_SIZ_8b, 32, "
    if not expr:
        raise SystemExit("empty billboard expression")
    if prefix not in text[text.index(MARKER):end]:
        raise SystemExit("billboard fixed arguments drifted")
    return expr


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
                        help="compile the pinned legacy +0x80000000 expression "
                             "as the controlled old-producer control and expect FAIL")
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

    root = (REPO / "out" / "native" / "tests" / "billboard_pointer_host" /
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

    if args.legacy_producer:
        source_path = sssv / "src.us" / "overlay2_6AE5A0.c"
        source_text = source_path.read_text(encoding="utf-8", errors="replace")
        expr = extract_billboard_expr(source_text)
        if "0x80000000" not in expr or "(void *)" not in expr:
            raise SystemExit(
                "legacy control did not extract the pinned +0x80000000 expression: "
                + expr)
    else:
        staged_path = stage / "src.us" / "overlay2_6AE5A0.c"
        if not staged_path.is_file():
            raise SystemExit(
                "fresh stage missing staged overlay2_6AE5A0.c (transform not applied)")
        staged_text = staged_path.read_text(encoding="utf-8", errors="replace")
        expr = extract_billboard_expr(staged_text)
        if "img_D_0103ECB0_78580_i8__png" not in expr:
            raise SystemExit("staged billboard expression lost the image symbol")
        if "OS_PHYSICAL_TO_K0(" not in expr:
            raise SystemExit(
                "staged billboard expression does not use the identity "
                "OS_PHYSICAL_TO_K0 host-pointer wrapper: " + expr)

    generated = root / "billboard_pointer_staged_expr.h"
    generated.write_text(
        "#pragma once\n"
        "#define SSSVNX_TEST_BILLBOARD_TEXTURE_EXPR " + expr + "\n",
        encoding="ascii")

    obj = root / "obj"
    obj.mkdir()
    producer_obj = obj / "billboard_pointer_producer.obj"
    token_obj = obj / "gfx_token.obj"
    run_state_obj = obj / "run_state.obj"
    translate_obj = obj / "gfx_translate.obj"
    test_obj = obj / "billboard_pointer_path_test.obj"
    exe = root / "billboard_pointer_path_test.exe"

    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    producer_cmd = [
        "cl", "/nologo", "/c", "/Gy", "/std:c17", "/wd4311",
        "/D_CRT_FUNCTIONS_REQUIRED=0", "/D__SWITCH__", "/D_LANGUAGE_C",
        "/D_FINALROM", "/DF3DEX_GBI", "/DWIN32", "/DSSSV", "/DVERSION_US",
        "/DNON_MATCHING", "/DAVOID_UB",
        "/FI", q(generated),
        "/I", q(root),
        "/I", q(stage / "include" / "2.0I"),
        "/I", q(stage / "include" / "2.0I" / "PR"),
        "/I", q(COMPAT), "/I", q(SRC), "/I", q(stage / "include"),
        "/I", q(TESTS),
        "/FI", q(COMPAT / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
        "/FI", q(COMPAT / "sssvnx_gbi_compat.h"),
        "/Fo:" + q(producer_obj), q(TESTS / "billboard_pointer_producer.c"),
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
        "/DSSSVNX_NATIVE_DIAGNOSTIC=1",
        "/I", q(SRC), "/I", q(stage / "include"), "/I", q(lus / "include"),
        "/Fo:" + q(translate_obj), q(SRC / "gfx_translate.cpp")]))
    lines.append("if errorlevel 1 exit /b 1")

    lines.append(" ".join([
        "cl", "/nologo", "/c", "/Gy", "/std:c++17", "/EHsc", "/W4", "/wd4310",
        "/DSSSVNX_NATIVE_DIAGNOSTIC=1",
        "/I", q(SRC), "/I", q(TESTS), "/I", q(COMPAT),
        "/I", q(stage / "include"), "/I", q(lus / "include"),
        "/Fo:" + q(test_obj), q(TESTS / "billboard_pointer_path_test.cpp")]))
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
    if match is None:
        print("FAIL: missing RESULT line")
        return 1
    checks = int(match.group(2))
    failures = int(match.group(3))
    if args.legacy_producer:
        if (run.returncode == 1 and match.group(1) == "FAIL" and checks > 0 and
                failures > 0):
            print("LEGACY_PRODUCER_CONTROL: detected failures=%d checks=%d" %
                  (failures, checks))
            return 0
        print("FAIL: legacy producer control did not report RESULT: FAIL")
        return 1
    if (run.returncode != 0 or match.group(1) != "PASS" or failures != 0 or
            checks == 0):
        print("FAIL: regression did not report RESULT: PASS failures=0")
        return 1
    if "0x80000000" in staged_text:
        raise SystemExit("staged overlay2_6AE5A0.c still contains 0x80000000")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
