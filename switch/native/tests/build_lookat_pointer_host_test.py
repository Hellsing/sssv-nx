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
"""

from __future__ import annotations

import argparse
import os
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
LUS = REPO.parent / "sssv-native" / "libultraship-nx"
PIN_COMMIT = "1ed404c386dba09450502b96b631643e343b09e3"
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def run_batch(build: Path, lines: list[str]) -> int:
    batch = build / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="utf-8", errors="replace")
    if proc.stdout:
        print(proc.stdout, end="")
    return proc.returncode


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing")
    if not Path(VCVARS).is_file():
        raise SystemExit("vcvars64.bat not found: " + VCVARS)

    root = REPO / "out" / "native" / "tests" / "lookat_pointer_host"
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)
    stage = root / "stage"

    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO), "--overlay2-linked"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    hilites = stage / "src.us" / "sssv" / "hilites.c"
    tortoise_h = stage / "src.us" / "sssv" / "animals" / "tortoise.h"
    if not hilites.is_file() or not tortoise_h.is_file():
        raise SystemExit("fresh stage missing staged hilites.c or tortoise.h")
    hilites_text = hilites.read_text(encoding="utf-8", errors="replace")
    if "0x1FFFFFFF" in hilites_text or ".l[0]" not in hilites_text or \
            ".l[1]" not in hilites_text:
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

    cmd = [
        "cl", "/nologo", "/c", "/Gy", "/std:c17", "/wd4311",
        "/D_CRT_FUNCTIONS_REQUIRED=0", "/D__SWITCH__", "/D_LANGUAGE_C",
        "/D_FINALROM", "/DF3DEX_GBI", "/DWIN32", "/DSSSV", "/DVERSION_US",
        "/DNON_MATCHING", "/DAVOID_UB",
        "/I", q(stage / "include" / "2.0I"),
        "/I", q(stage / "include" / "2.0I" / "PR"),
        "/I", q(COMPAT), "/I", q(SRC), "/I", q(stage / "include"),
        "/FI", q(COMPAT / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
        "/FI", q(COMPAT / "sssvnx_gbi_compat.h"),
        "/Fo:" + q(producer_obj), q(TESTS / "lookat_pointer_producer.c"),
    ]
    lines.append(" ".join(cmd))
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
        "/I", q(SRC), "/I", q(stage / "include"), "/I", q(LUS / "include"),
        "/Fo:" + q(translate_obj), q(SRC / "gfx_translate.cpp")]))
    lines.append("if errorlevel 1 exit /b 1")

    lines.append(" ".join([
        "cl", "/nologo", "/c", "/Gy", "/std:c++17", "/EHsc", "/W4", "/wd4310",
        "/I", q(SRC), "/I", q(TESTS), "/I", q(COMPAT),
        "/I", q(stage / "include"), "/I", q(LUS / "include"),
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

    run = subprocess.run([str(exe)], cwd=str(REPO), stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True,
                         encoding="utf-8", errors="replace")
    print(run.stdout, end="")
    if run.returncode != 0:
        return run.returncode
    if "RESULT: PASS" not in run.stdout or "failures=0" not in run.stdout:
        print("FAIL: regression did not report RESULT: PASS failures=0")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
