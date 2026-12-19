#!/usr/bin/env python3
"""Build and run the portable ROM discovery/verification host regression."""
from __future__ import annotations

import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
ROM = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
ROOT = REPO / "out" / "native" / "tests" / "rom_discovery"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    if not ROM.is_file():
        print("SKIP: authorized local ROM missing at %s" % ROM)
        return 77
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    exe = ROOT / "rom_discovery_test"
    work = ROOT / "work"
    q = lambda p: shlex.quote(wsl_path(p))
    cmd = (
        "gcc -std=c17 -O1 -g -Wall -Wextra -Werror -Wno-format-truncation "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        "-fno-omit-frame-pointer -I%s %s %s %s -o %s && %s %s %s"
        % (
            q(SRC), q(SRC / "sssvnx_rom_core.c"),
            q(SRC / "sssvnx_sha256.c"),
            q(TESTS / "rom_discovery_test.c"),
            q(exe), q(exe), q(ROM), q(work),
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
