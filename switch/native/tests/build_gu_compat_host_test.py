#!/usr/bin/env python3
"""Build and run the Session-31 host-side GU compatibility regression.

Stages a fresh pinned mkst/sssv source tree, then against the real staged 2.0I
headers and the real switch/native/src/gu_compat.c:

  * gu_probe_host.c: the supplied 62-check GU probe (float output, independent
    s15.16 decode, perspective/hilite/reflect/rotate),
  * gu_extra_probe.c: overlay-2 live perspective, raw signed packing words,
    rotated/unequal/near-opposite Hilite projections, Reflect axes and
    guRotateRPYF guard,
  * gu_translate_payload_test.cpp: real guLookAtHilite/guLookAtReflect output
    through staged gSPLookAtX/Y -> real gfx_token.c -> production
    gfx_translate.cpp, plus the staged SDK gSPLookAt macro comparison.

MSVC normal builds run both C probes and the payload test. clang-cl UBSan
builds (undefined,float-cast-overflow) run the C probes and fail on any
runtime error. All build products stay under out/native/tests/gu_compat_host.
No ROM or pinned checkout is modified.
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
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")
CLANG_CL = os.environ.get(
    "SSSVNX_CLANG_CL",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Tools"
    r"\Llvm\x64\bin\clang-cl.exe")
PROBE_CHECKS = 62
PROBE_RED_FAILURES = 43
EXTRA_CHECKS = 178
EXTRA_RED_FAILURES = 58
PAYLOAD_CHECKS = 29


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def run_batch(work: Path, name: str, lines: list[str], timeout: int = 300):
    batch = work / (name + ".bat")
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    return subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True, encoding="utf-8", errors="replace",
                          timeout=timeout)


def git_head_and_clean(path: Path, expected: str, label: str) -> None:
    head = subprocess.run(["git", "-C", str(path), "rev-parse", "HEAD"],
                          capture_output=True, text=True, timeout=30)
    if head.returncode != 0 or head.stdout.strip() != expected:
        raise SystemExit("%s checkout is not at %s" % (label, expected))
    diff = subprocess.run(["git", "-C", str(path), "diff",
                           "--ignore-cr-at-eol", "--quiet"], timeout=30)
    if diff.returncode != 0:
        raise SystemExit("%s checkout has tracked modifications" % label)


def check_output(name: str, run, expected_checks: int, expect_red: bool,
                 expected_red_failures: int = -1) -> bool:
    out = run.stdout
    err = run.stderr
    combined = out + err
    print("--- %s ---" % name)
    print(combined, end="" if combined.endswith("\n") else "\n")
    failures = None
    m = re.search(r"GU_PROBE checks=(\d+) failures=(\d+)", combined)
    if m:
        failures = int(m.group(2))
        checks = int(m.group(1))
        if checks != expected_checks:
            print("FAIL: %s checks %d != %d" % (name, checks, expected_checks))
            return False
    else:
        m = re.search(r"GU_EXTRA checks=(\d+) failures=(\d+)", combined)
        if not m:
            print("FAIL: %s missing result marker" % name)
            return False
        checks = int(m.group(1))
        failures = int(m.group(2))
        if checks != expected_checks:
            print("FAIL: %s checks %d != %d" % (name, checks, expected_checks))
            return False
    if expect_red:
        if failures == 0:
            print("FAIL: %s unexpectedly passed during RED baseline" % name)
            return False
        if expected_red_failures >= 0 and failures != expected_red_failures:
            print("FAIL: %s RED failures=%d expected=%d" %
                  (name, failures, expected_red_failures))
            return False
        return True
    if failures != 0 or run.returncode != 0:
        print("FAIL: %s failures=%d exit=%d" % (name, failures, run.returncode))
        return False
    if "runtime error:" in combined or "UndefinedBehaviorSanitizer" in combined:
        print("FAIL: %s reported UBSan output" % name)
        return False
    return True


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--lus", default=str(LUS))
    parser.add_argument("--expect-red", action="store_true",
                        help="expect the pre-fix 43/62 probe failures and UBSan")
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    lus = Path(args.lus).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing")
    if not (lus / "include" / "fast" / "f3dex.h").is_file():
        raise SystemExit("pinned libultraship checkout missing")
    if not Path(VCVARS).is_file():
        raise SystemExit("vcvars64.bat not found: " + VCVARS)
    if not Path(CLANG_CL).is_file():
        raise SystemExit("clang-cl not found: " + CLANG_CL)
    git_head_and_clean(sssv, PIN_COMMIT, "pinned sssv")
    git_head_and_clean(lus, LUS_PIN, "pinned libultraship")

    root = REPO / "out" / "native" / "tests" / "gu_compat_host"
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)
    stage = root / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO), "--overlay2-linked"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
        timeout=300)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    # Copy only the SDK headers needed by the source (no IDO libc shadowing).
    hi = root / "hostinc"
    hi.mkdir()
    shutil.copytree(stage / "include" / "2.0I" / "PR", hi / "PR")
    shutil.copyfile(stage / "include" / "2.0I" / "ultra64.h", hi / "ultra64.h")

    common_c = [
        "/nologo", "/std:c17", "/O1", "/W3",
        "/D__SWITCH__", "/D_LANGUAGE_C", "/D_FINALROM", "/DF3DEX_GBI",
        "/DWIN32", "/DSSSV", "/DVERSION_US", "/DNON_MATCHING", "/DAVOID_UB",
        "/I", q(hi), "/I", q(hi / "PR"), "/I", q(COMPAT), "/I", q(SRC),
        "/FI", q(TESTS / "host_gu_compat.h"),
        "/FI", q(COMPAT / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
    ]
    ubsan_c = [
        "/nologo", "/std:c17", "/O1",
        "-fsanitize=undefined,float-cast-overflow",
        "/D__SWITCH__", "/D_LANGUAGE_C", "/D_FINALROM", "/DF3DEX_GBI",
        "/DWIN32", "/DSSSV", "/DVERSION_US", "/DNON_MATCHING", "/DAVOID_UB",
        "/I", q(hi), "/I", q(hi / "PR"), "/I", q(COMPAT), "/I", q(SRC),
        "/FI", q(TESTS / "host_gu_compat.h"),
        "/FI", q(COMPAT / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
    ]

    # 1. MSVC normal GU probe, extra probe and payload test.
    objs = root / "normal"
    objs.mkdir()
    gu_obj = objs / "gu_compat.obj"
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    lines.append("cl " + " ".join(common_c + [
        "/c", "/Fo" + q(gu_obj), q(SRC / "gu_compat.c")]))
    lines.append("if errorlevel 1 exit /b 1")
    probe_obj = objs / "gu_probe.obj"
    lines.append("cl " + " ".join(common_c + [
        "/c", "/Fo" + q(probe_obj), q(TESTS / "gu_probe_host.c")]))
    lines.append("if errorlevel 1 exit /b 1")
    extra_obj = objs / "gu_extra.obj"
    lines.append("cl " + " ".join(common_c + [
        "/c", "/Fo" + q(extra_obj), q(TESTS / "gu_extra_probe.c")]))
    lines.append("if errorlevel 1 exit /b 1")
    probe_exe = objs / "gu_probe.exe"
    lines.append("cl /nologo /Fe:" + q(probe_exe) + " " + q(gu_obj) + " " +
                 q(probe_obj) + " /link /OPT:REF")
    lines.append("if errorlevel 1 exit /b 1")
    extra_exe = objs / "gu_extra.exe"
    lines.append("cl /nologo /Fe:" + q(extra_exe) + " " + q(gu_obj) + " " +
                 q(extra_obj) + " /link /OPT:REF")
    lines.append("if errorlevel 1 exit /b 1")

    producer_obj = objs / "gu_payload_producer.obj"
    lines.append("cl " + " ".join(common_c + [
        "/FI", q(COMPAT / "sssvnx_gbi_compat.h"),
        "/c", "/Fo" + q(producer_obj), q(TESTS / "gu_payload_producer.c")]))
    lines.append("if errorlevel 1 exit /b 1")
    token_obj = objs / "gfx_token.obj"
    lines.append("cl /nologo /c /Gy /std:c17 /I " + q(TESTS / "fake_switch") +
                 " /I " + q(COMPAT) + " /I " + q(SRC) + " /Fo" + q(token_obj) +
                 " " + q(SRC / "gfx_token.c"))
    lines.append("if errorlevel 1 exit /b 1")
    run_state_obj = objs / "run_state.obj"
    lines.append("cl /nologo /c /Gy /std:c17 /I " + q(SRC) + " /Fo" +
                 q(run_state_obj) + " " + q(SRC / "run_state.c"))
    lines.append("if errorlevel 1 exit /b 1")
    translate_obj = objs / "gfx_translate.obj"
    lines.append("cl /nologo /c /Gy /std:c++17 /EHsc /W4 /I " + q(SRC) +
                 " /I " + q(stage / "include") + " /I " + q(lus / "include") +
                 " /Fo" + q(translate_obj) + " " + q(SRC / "gfx_translate.cpp"))
    lines.append("if errorlevel 1 exit /b 1")
    payload_test_obj = objs / "gu_translate_payload_test.obj"
    lines.append("cl /nologo /c /Gy /std:c++17 /EHsc /W4 /wd4310 /I " +
                 q(SRC) + " /I " + q(TESTS) + " /I " + q(COMPAT) + " /I " +
                 q(stage / "include") + " /I " + q(lus / "include") +
                 " /Fo" + q(payload_test_obj) + " " +
                 q(TESTS / "gu_translate_payload_test.cpp"))
    lines.append("if errorlevel 1 exit /b 1")
    payload_exe = objs / "gu_translate_payload_test.exe"
    lines.append("cl /nologo /Fe:" + q(payload_exe) + " " + q(gu_obj) + " " +
                 q(producer_obj) + " " + q(payload_test_obj) + " " +
                 q(translate_obj) + " " + q(token_obj) + " " +
                 q(run_state_obj) + " /link /OPT:REF")
    lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")
    build = run_batch(root, "build_normal", lines)
    if build.returncode != 0:
        print(build.stdout)
        print(build.stderr)
        return 1

    ok = True
    for exe, label, checks, red_failures in (
            (probe_exe, "GU probe (MSVC normal)", PROBE_CHECKS,
             PROBE_RED_FAILURES),
            (extra_exe, "GU extra probe (MSVC normal)", EXTRA_CHECKS,
             EXTRA_RED_FAILURES)):
        run = subprocess.run([str(exe)], cwd=str(REPO), stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True, encoding="utf-8",
                             errors="replace", timeout=120)
        if args.expect_red:
            ok = check_output(label, run, checks, True, red_failures) and ok
        else:
            ok = check_output(label, run, checks, False) and ok
    if not args.expect_red:
        run = subprocess.run([str(payload_exe)], cwd=str(REPO),
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             text=True, encoding="utf-8", errors="replace",
                             timeout=120)
        print("--- GU LookAt payload producer-to-translator ---")
        print(run.stdout, end="" if run.stdout.endswith("\n") else "\n")
        if run.stderr:
            print(run.stderr, end="" if run.stderr.endswith("\n") else "\n")
        match = re.search(r"^RESULT: (PASS|FAIL) checks=(\d+) failures=(\d+)$",
                          run.stdout, re.MULTILINE)
        if (run.returncode != 0 or match is None or match.group(1) != "PASS" or
                int(match.group(2)) != PAYLOAD_CHECKS or
                int(match.group(3)) != 0):
            print("FAIL: GU LookAt payload test did not report "
                  "RESULT: PASS checks=%d failures=0" % PAYLOAD_CHECKS)
            ok = False

    # 2. clang-cl UBSan GU probe and extra probe (recoverable UB is stderr).
    ubs = root / "ubsan"
    ubs.mkdir()
    gu_u = ubs / "gu_compat.obj"
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    for src, obj in ((SRC / "gu_compat.c", gu_u),
                     (TESTS / "gu_probe_host.c", ubs / "gu_probe.obj"),
                     (TESTS / "gu_extra_probe.c", ubs / "gu_extra.obj")):
        lines.append(q(CLANG_CL) + " " + " ".join(
            ubsan_c + ["/c", "/Fo" + q(obj), q(src)]))
        lines.append("if errorlevel 1 exit /b 1")
    for obj, exe in ((ubs / "gu_probe.obj", ubs / "gu_probe_ubsan.exe"),
                     (ubs / "gu_extra.obj", ubs / "gu_extra_ubsan.exe")):
        lines.append(q(CLANG_CL) + " /nologo /Fe:" + q(exe) + " " + q(gu_u) +
                     " " + q(obj) + " -fsanitize=undefined,float-cast-overflow")
        lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")
    build = run_batch(root, "build_ubsan", lines)
    if build.returncode != 0:
        print(build.stdout)
        print(build.stderr)
        return 1
    for exe, label, checks, red_failures in (
            (ubs / "gu_probe_ubsan.exe", "GU probe (clang-cl UBSan)",
             PROBE_CHECKS, PROBE_RED_FAILURES),
            (ubs / "gu_extra_ubsan.exe", "GU extra probe (clang-cl UBSan)",
             EXTRA_CHECKS, EXTRA_RED_FAILURES)):
        run = subprocess.run([str(exe)], cwd=str(REPO), stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, text=True, encoding="utf-8",
                             errors="replace", timeout=120)
        if args.expect_red:
            ok = check_output(label, run, checks, True, red_failures) and ok
            if "gu_compat.c:45" not in (run.stdout + run.stderr) or \
                    "gu_compat.c:42" not in (run.stdout + run.stderr):
                print("FAIL: %s did not reproduce UBSan lines 42/45" % label)
                ok = False
        else:
            ok = check_output(label, run, checks, False) and ok

    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
