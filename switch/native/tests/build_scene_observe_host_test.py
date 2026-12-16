#!/usr/bin/env python3
"""Build and run the host regression for switch/native/src/scene_observe.c.

Compiles the real production module and the checked-in compat header with WSL
GCC ASan+UBSan. No console, ROM, or game source is required.
"""

from __future__ import annotations

import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
DEFAULT_ROOT = REPO / "out" / "native" / "tests" / "scene_observe_host"


def wsl_path(path: Path) -> str:
    resolved = path.resolve()
    text = str(resolved)
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    module = SRC / "scene_observe.c"
    header = COMPAT / "sssvnx_scene_observe.h"
    test = TESTS / "scene_observe_host_test.c"
    for path in (header, module, test):
        if not path.is_file():
            print("missing required file: %s" % path)
            return 2
    root = DEFAULT_ROOT.resolve()
    root.mkdir(parents=True, exist_ok=True)
    exe = root / "scene_observe_host_test"
    cmd = (
        "gcc -std=c17 -O1 -g -Wall -Wextra -Werror -pthread "
        "-fsanitize=address,undefined -fno-omit-frame-pointer "
        "-I%s %s %s -o %s && %s"
        % (shlex.quote(wsl_path(COMPAT)), shlex.quote(wsl_path(module)),
           shlex.quote(wsl_path(test)), shlex.quote(wsl_path(exe)),
           shlex.quote(wsl_path(exe)))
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
