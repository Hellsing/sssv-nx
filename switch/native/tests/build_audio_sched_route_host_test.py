#!/usr/bin/env python3
"""Build/run the audio scheduler routing and M_AUDTASK validation host test."""
from __future__ import annotations

import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
ROOT = REPO / "out" / "native" / "tests" / "audio_sched_route_host"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    required = [
        SRC / "sched_audio_route.c",
        SRC / "audio_task.c",
        TESTS / "audio_sched_route_host_test.c",
        PIN / "include" / "2.0I" / "PR" / "libaudio.h",
    ]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    ROOT.mkdir(parents=True, exist_ok=True)
    exe = ROOT / "audio_sched_route_host_test"
    cmd = (
        "gcc -std=c17 -O1 -g -Wall -Wextra -Werror -pthread "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        "-D_LANGUAGE_C -D_FINALROM -DF3DEX_GBI -DSSSV -DVERSION_US "
        "-DNON_MATCHING -DAVOID_UB -DNDEBUG "
        "-I%s -I%s -I%s -idirafter %s -idirafter %s "
        "%s %s %s -o %s && timeout 30s %s"
        % (
            shlex.quote(wsl_path(COMPAT)),
            shlex.quote(wsl_path(SRC)),
            shlex.quote(wsl_path(PIN / "src.us" / "libultra" / "audio")),
            shlex.quote(wsl_path(PIN / "include" / "2.0I" / "PR")),
            shlex.quote(wsl_path(PIN / "include" / "2.0I")),
            shlex.quote(wsl_path(SRC / "sched_audio_route.c")),
            shlex.quote(wsl_path(SRC / "audio_task.c")),
            shlex.quote(wsl_path(TESTS / "audio_sched_route_host_test.c")),
            shlex.quote(wsl_path(exe)),
            shlex.quote(wsl_path(exe)),
        )
    )
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", cmd],
                              capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired:
        print("TIMEOUT: audio_sched_route_host_test build/run exceeded 120s")
        return 124
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
