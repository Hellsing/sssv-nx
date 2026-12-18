#!/usr/bin/env python3
"""Build and run the audio mixer primitive host regression (WSL GCC ASan/UBSan)."""
from __future__ import annotations

import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "audio_mixer_host"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    header = SRC / "audio_mixer.h"
    module = SRC / "audio_mixer.c"
    test = TESTS / "audio_mixer_host_test.c"
    missing = [str(p) for p in (header, module, test) if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    ROOT.mkdir(parents=True, exist_ok=True)
    exe = ROOT / "audio_mixer_host_test"
    cmd = (
        "gcc -std=c17 -O1 -g -Wall -Wextra -Werror -pthread "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        "-fno-omit-frame-pointer -I%s %s %s -o %s && %s"
        % (shlex.quote(wsl_path(SRC)), shlex.quote(wsl_path(module)),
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
