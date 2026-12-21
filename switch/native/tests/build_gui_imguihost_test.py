#!/usr/bin/env python3
"""Build and run the actual-ImGui host harness for the production R3 menu.

Uses the real production switch/native/src/sssv_gui.cpp and cached ImGui
library sources from a local native build, with minimal fake libultraship
platform seams.  Exercises actual menu rendering, controller navigation,
confirmation dialogs (B/R3 cancellation), slider commits, deadzone SDK object
updates, scaling and viewport fitting.

The harness is run in both the plain host reference profile and the actual
Switch SDK profile (style.ScaleAllSizes(2.0f) + io.FontGlobalScale = 2.0f),
each for the functional suite and the responsive layout matrix suite.
"""
from __future__ import annotations

import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "gui_imguihost"

BUILD_ID = "m04a-s58-host-layout"
PIN_FILE = REPO / "switch" / "native" / "pins.cmake"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def q(path: Path) -> str:
    return shlex.quote(wsl_path(path))


def read_pins() -> tuple[str, str] | None:
    text = PIN_FILE.read_text(encoding="utf-8")
    ss = re.search(r'set\(SSSVNX_SSSV_PIN\s+"([0-9a-f]{40})"', text)
    lus = re.search(r'set\(SSSVNX_LUS_PIN\s+"([0-9a-f]{40})"', text)
    if not ss or not lus:
        return None
    return ss.group(1), lus.group(1)


def imgui_version(imgui: Path) -> tuple[int, int, int] | None:
    header = imgui / "imgui.h"
    try:
        text = header.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    match = re.search(r'#define\s+IMGUI_VERSION\s+"(\d+)\.(\d+)(?:\.(\d+))?', text)
    if not match:
        return None
    return int(match.group(1)), int(match.group(2)), int(match.group(3) or 0)


def find_imgui() -> Path | None:
    candidates = [REPO / "out" / "native" / "build-m04a-s57-audio" / "_deps" / "imgui-src"]
    candidates += sorted((REPO / "out" / "native").glob("build-*/_deps/imgui-src"))
    for imgui in candidates:
        required = ("imgui.cpp", "imgui.h", "imgui_draw.cpp", "imgui_tables.cpp",
                    "imgui_widgets.cpp", "imgui_internal.h")
        if not all((imgui / name).is_file() for name in required):
            continue
        version = imgui_version(imgui)
        if version is None or version < (1, 91, 4):
            continue
        return imgui
    return None


def main() -> int:
    pins = read_pins()
    if pins is None:
        print("ERROR: unable to read pins from switch/native/pins.cmake",
              file=sys.stderr)
        return 1
    sssv_pin, lus_pin = pins
    imgui = find_imgui()
    if imgui is None:
        print("SKIP: cached ImGui >= 1.91.4 sources not found under out/native")
        return 77
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    exe = ROOT / "gui_imguihost_test"
    sources = [
        SRC / "sssv_gui.cpp",
        SRC / "mods.c",
        imgui / "imgui.cpp",
        imgui / "imgui_draw.cpp",
        imgui / "imgui_tables.cpp",
        imgui / "imgui_widgets.cpp",
        TESTS / "gui_imguihost_test.cpp",
    ]
    includes = [
        TESTS / "fake_gui_lus",
        SRC,
        COMPAT,
        imgui,
    ]
    inc_flags = " ".join("-I" + q(p) for p in includes)
    src_flags = " ".join(q(p) for p in sources)
    defines = [
        f'-DSSSVNX_BUILD_ID="{BUILD_ID}"',
        '-DSSSVNX_DISPLAY_VERSION="0.1.0-preview.1-host"',
        f'-DSSSVNX_SSSV_PIN="{sssv_pin}"',
        f'-DSSSVNX_LUS_PIN="{lus_pin}"',
    ]
    def_flags = " ".join(shlex.quote(d) for d in defines)
    compile_cmd = (
        "g++ -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        f"{def_flags} {inc_flags} {src_flags} -o {q(exe)}"
    )
    try:
        build = subprocess.run(["wsl", "bash", "-lc", compile_cmd],
                               capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired:
        print("ERROR: ImGui host harness compile timed out", file=sys.stderr)
        return 1
    if build.stdout:
        print(build.stdout, end="")
    if build.stderr:
        print(build.stderr, end="", file=sys.stderr)
    if build.returncode != 0:
        return build.returncode
    failures = 0
    runs = [
        ("functional", "unscaled", []),
        ("functional", "switch2x", ["--switch-scale"]),
        ("layout", "unscaled", ["--layout"]),
        ("layout", "switch2x", ["--layout", "--switch-scale"]),
    ]
    state_re = re.compile(
        r"^SSSV_NATIVE_GUI_STATE visible=[01] screen=(hidden|progress|no-rom|error|menu) "
        r"cat=[A-Z]+ region=(sidebar|content) item=\d+ modal=[a-z-]+ "
        r"modal_focus=(cancel|confirm) modal_vertical=[01] scale=\d+ diag=[01] "
        r"action=\d+ scroll=\d+$")
    settings_re = re.compile(
        r"^SSSV_NATIVE_GUI_SETTINGS version=\d+ master=\d+ music=\d+ sfx=\d+ "
        r"muted=\d+ fps=\d+ mode=\d+ deadzone=\d+ scale=\d+ opacity=\d+ diag=\d+ "
        r"rebuild=\d+$")
    confirm_re = re.compile(
        r"^SSSV_NATIVE_GUI_CONFIRM name=(rebuild|restore-all|restore-controls|"
        r"restore-audio) result=(accepted|cancelled) focus=(cancel|confirm)$")
    for suite, profile, args in runs:
        arg_text = " ".join(shlex.quote(a) for a in args)
        cmd = f"{q(exe)} {arg_text}".strip()
        try:
            proc = subprocess.run(
                ["wsl", "bash", "-lc", f"cd {q(ROOT)} && {cmd}"],
                capture_output=True, text=True, timeout=300)
        except subprocess.TimeoutExpired:
            print(f"ERROR: {suite}/{profile} timed out", file=sys.stderr)
            failures += 1
            continue
        print(f"--- {suite} / {profile} ---")
        marker_lines = []
        if proc.stdout:
            for line in proc.stdout.splitlines():
                if line.startswith("SSSV_NATIVE_GUI_"):
                    marker_lines.append(line)
                else:
                    print(line)
        # Verify the actual C++ marker emitter formats the HIL observer parses.
        bad_markers = []
        for line in marker_lines:
            if line.startswith("SSSV_NATIVE_GUI_STATE "):
                ok = bool(state_re.fullmatch(line))
            elif line.startswith("SSSV_NATIVE_GUI_SETTINGS "):
                ok = bool(settings_re.fullmatch(line))
            elif line.startswith("SSSV_NATIVE_GUI_CONFIRM "):
                ok = bool(confirm_re.fullmatch(line))
            else:
                ok = False
            if not ok:
                bad_markers.append(line)
        print(f"markers: lines={len(marker_lines)} bad={len(bad_markers)}")
        for line in bad_markers[:5]:
            print(f"BAD_MARKER: {line}", file=sys.stderr)
        if bad_markers:
            failures += 1
        if proc.stderr:
            print(proc.stderr, end="", file=sys.stderr)
        if proc.returncode != 0:
            failures += 1
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
