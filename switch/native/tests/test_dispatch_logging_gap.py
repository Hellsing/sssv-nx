#!/usr/bin/env python3
"""Host regression for the overlay frame logging gap.

Extracts the actual ``sssv_native_overlay_frame`` function and its one-shot
flags from switch/native/src/libultra_compat.c, compiles them with the real
overlay_dispatch.h and stubs for the two overlay entrypoints, and calls them in
the staged menu-to-game sequence 1, 1, 0, 0. This proves that the process-wide
one-shot enter/return logs are consumed by the menu and that both ID 0 calls
reach overlay 2 without emitting ID 0 enter/return lines.

The optional diagnostic build (-DSSSVNX_NATIVE_DIAGNOSTIC=1) additionally
proves the new one-shot after-return marker once without changing production.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
SRC = REPO / "switch" / "native" / "src"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def extract_dispatch(text: str) -> str:
    start = text.index("void sssv_native_overlay_frame(s8 overlay_id) {")
    depth = 0
    end = None
    for i in range(start, len(text)):
        ch = text[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                end = i + 1
                break
    if end is None:
        raise SystemExit("could not extract sssv_native_overlay_frame")
    return text[start:end]


def main() -> int:
    root = REPO / "out" / "native" / "tests" / "dispatch_logging_host"
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)

    stage = root / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO), "--overlay2-linked"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    staged_thread6 = (stage / "src.us" / "core" / "thread6.c").read_text(
        encoding="utf-8", errors="replace")
    if "sssv_native_overlay_frame(D_80152E90);" not in staged_thread6:
        print("FAIL: staged thread6.c dispatch call missing")
        return 1
    staged_main = (stage / "src.us" / "main_7770.c").read_text(
        encoding="utf-8", errors="replace")
    if "sssv_native_overlay_load(id);" not in staged_main:
        print("FAIL: staged main_7770.c overlay load marker missing")
        return 1

    source = (SRC / "libultra_compat.c").read_text(
        encoding="utf-8", errors="replace")
    dispatch = extract_dispatch(source)
    flags = []
    for name in ("g_overlayFrameLoggedEnter", "g_overlayFrameLoggedReturn"):
        m = re.search(r"static int %s = 0;" % name, source)
        if not m:
            raise SystemExit("missing one-shot flag " + name)
        flags.append(m.group(0))

    harness = root / "dispatch_host_test.c"
    harness.write_text(
        '#include <stdint.h>\n'
        '#include <stdio.h>\n'
        'typedef int8_t s8;\n'
        '#include "overlay_dispatch.h"\n\n'
        'static int g_menu_calls;\n'
        'static int g_game_calls;\n'
        'void func_80294E50_6384F0(void) { ++g_menu_calls; }\n'
        'void func_80294E50_6A6500(void) { ++g_game_calls; }\n'
        'void sssv_run_state_fail(const char *reason) { (void)reason; }\n\n'
        + "\n".join(flags) + "\n\n"
        + dispatch + "\n\n"
        'int main(void) {\n'
        '    const int sequence[4] = { 1, 1, 0, 0 };\n'
        '    int i;\n'
        '    for (i = 0; i < 4; ++i) {\n'
        '        sssv_native_overlay_frame((s8)sequence[i]);\n'
        '    }\n'
        '    printf("CALLS menu=%d game=%d\\n", g_menu_calls, g_game_calls);\n'
        '    return 0;\n'
        '}\n', encoding="ascii")

    common = ["cl", "/nologo", "/std:c17", "/I", q(SRC)]
    results = {}
    for mode in ("production", "diagnostic"):
        exe = root / ("dispatch_%s.exe" % mode)
        defines = ["/DSSSVNX_NATIVE_OVERLAY2_LINKED=1"]
        if mode == "diagnostic":
            defines.append("/DSSSVNX_NATIVE_DIAGNOSTIC=1")
        lines = ["@echo off", 'call "%s" >nul' % VCVARS]
        cmd = common + defines + ["/Fe:" + q(exe), q(harness), "/Fo:" + q(root)]
        lines.append(" ".join(cmd))
        lines.append("if errorlevel 1 exit /b 1")
        batch = root / ("build_%s.bat" % mode)
        batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
        build = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                               text=True, encoding="utf-8", errors="replace")
        if build.returncode != 0:
            print(build.stdout)
            return build.returncode
        run = subprocess.run([str(exe)], cwd=str(REPO),
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             text=True)
        out = run.stdout
        results[mode] = out
        print("--- %s ---" % mode)
        print(out.rstrip())
        if "CALLS menu=2 game=2" not in out:
            print("FAIL: %s did not dispatch menu/menu/game/game" % mode)
            return 1
        if out.count("SSSV_NATIVE_OVERLAY_FRAME enter id=1") != 1:
            print("FAIL: %s enter id=1 count" % mode)
            return 1
        if out.count("SSSV_NATIVE_OVERLAY_FRAME return id=1") != 1:
            print("FAIL: %s return id=1 count" % mode)
            return 1
        if "enter id=0" in out or "return id=0" in out:
            print("FAIL: %s unexpectedly logged overlay-2 frame markers" % mode)
            return 1
        if mode == "production":
            if "SSSV_NATIVE_OVERLAY2 callee_return" in out:
                print("FAIL: production emitted diagnostic marker")
                return 1
        else:
            if out.count("SSSV_NATIVE_OVERLAY2 callee_return") != 1:
                print("FAIL: diagnostic callee_return count")
                return 1

    print("RESULT PASS dispatch=1,1,0,0 menu=2 game=2 "
          "production_enter_return=id1_only diagnostic_callee_return=1")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
