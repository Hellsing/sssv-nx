#!/usr/bin/env python3
"""Build and run the actual-ImGui host harness for the production R3 menu.

Uses the real production switch/native/src/sssv_gui.cpp and cached ImGui
library sources from a local native build, with minimal fake libultraship
platform seams.  Exercises actual menu rendering, controller navigation,
confirmation dialogs (B/R3 cancellation), slider commits, deadzone SDK object
updates, scaling and viewport fitting.
"""
from __future__ import annotations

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


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def find_imgui() -> Path | None:
    candidates = [REPO / "out" / "native" / "build-m04a-s56-audio" / "_deps" / "imgui-src"]
    candidates += sorted((REPO / "out" / "native").glob("build-*/_deps/imgui-src"))
    for imgui in candidates:
        if (imgui / "imgui.cpp").is_file() and (imgui / "imgui.h").is_file():
            return imgui
    return None


def main() -> int:
    imgui = find_imgui()
    if imgui is None:
        print("SKIP: cached ImGui sources not found under out/native")
        return 77
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    exe = ROOT / "gui_imguihost_test"
    q = lambda p: shlex.quote(wsl_path(p))
    sources = [
        SRC / "sssv_gui.cpp",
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
    cmd = (
        "g++ -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-parameter "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        f"{inc_flags} {src_flags} -o {q(exe)} && {q(exe)}"
    )
    proc = subprocess.run(["wsl", "bash", "-lc", cmd],
                          capture_output=True, text=True)
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
