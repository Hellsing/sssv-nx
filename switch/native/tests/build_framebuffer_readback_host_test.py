#!/usr/bin/env python3
"""Build and run the host regression for the framebuffer readback contract.

Compiles the real production modules:
  switch/native/src/framebuffer_readback.c
  switch/native/src/framebuffer_sync.cpp
with WSL GCC/G++ ASan+UBSan. No console, ROM, or game source is required.
"""

from __future__ import annotations

import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
DEFAULT_ROOT = REPO / "out" / "native" / "tests" / "framebuffer_readback_host"


def wsl_path(path: Path) -> str:
    resolved = path.resolve()
    text = str(resolved)
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    sources = [
        SRC / "framebuffer_readback.h",
        SRC / "framebuffer_readback.c",
        SRC / "framebuffer_sync.h",
        SRC / "framebuffer_sync.cpp",
    ]
    test = TESTS / "framebuffer_readback_host_test.cpp"
    missing = [path for path in [*sources, test] if not path.is_file()]
    if missing:
        for path in missing:
            print("missing required file: %s" % path)
        return 2
    root = DEFAULT_ROOT.resolve()
    root.mkdir(parents=True, exist_ok=True)
    obj = root / "framebuffer_readback.o"
    obj_sync = root / "framebuffer_sync.o"
    exe = root / "framebuffer_readback_host_test"
    cmd = (
        "set -e; "
        "gcc -std=c17 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined "
        "-fno-omit-frame-pointer -I%s -c %s -o %s; "
        "g++ -std=c++17 -O1 -g -Wall -Wextra -Werror -pthread "
        "-fsanitize=address,undefined -fno-omit-frame-pointer -I%s -c %s -o %s; "
        "g++ -std=c++17 -O1 -g -Wall -Wextra -Werror -pthread "
        "-fsanitize=address,undefined -fno-omit-frame-pointer -I%s %s %s %s -o %s; "
        "%s"
        % (
            shlex.quote(wsl_path(SRC)), shlex.quote(wsl_path(sources[1])),
            shlex.quote(wsl_path(obj)),
            shlex.quote(wsl_path(SRC)), shlex.quote(wsl_path(sources[3])),
            shlex.quote(wsl_path(obj_sync)),
            shlex.quote(wsl_path(SRC)), shlex.quote(wsl_path(test)),
            shlex.quote(wsl_path(obj)), shlex.quote(wsl_path(obj_sync)),
            shlex.quote(wsl_path(exe)), shlex.quote(wsl_path(exe)),
        )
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
