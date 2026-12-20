#!/usr/bin/env python3
"""Build/run portable filesystem path/ownership safety host test."""
from __future__ import annotations

import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "filesystem_safety"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    if ROOT.exists():
        shutil.rmtree(ROOT)
    work = ROOT / "work"
    work.mkdir(parents=True)
    exe = ROOT / "filesystem_safety_host_test"
    q = lambda p: shlex.quote(wsl_path(p))
    cmd = (
        "gcc -std=c17 -O1 -g -Wall -Wextra -Werror "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        f"-I{q(SRC)} {q(SRC / 'sssvnx_fs.c')} "
        f"{q(TESTS / 'filesystem_safety_host_test.c')} -o {q(exe)} "
        f"&& {q(exe)} {q(work)}"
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
