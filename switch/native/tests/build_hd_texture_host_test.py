#!/usr/bin/env python3
"""Build/run the optional HD texture pack core host regression."""
from __future__ import annotations

import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "hd_texture_host"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def q(path: Path) -> str:
    return shlex.quote(wsl_path(path))


def find_json_include() -> Path | None:
    candidates = [REPO / "out" / "native" / "build-m04a-s57-audio" / "_deps" /
                  "nlohmann_json-src" / "include"]
    candidates += [p / "include" for p in sorted(
        (REPO / "out" / "native").glob("build-*/_deps/nlohmann_json-src"))]
    for c in candidates:
        if (c / "nlohmann" / "json.hpp").is_file():
            return c
    return None


def main() -> int:
    json_inc = find_json_include()
    if json_inc is None:
        print("SKIP: cached nlohmann/json headers not found under out/native")
        return 77
    required = [SRC / "hd_texture_core.cpp", SRC / "hd_texture_core.h",
                TESTS / "hd_texture_host_test.cpp"]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    ROOT.mkdir(parents=True, exist_ok=True)
    exe = ROOT / "hd_texture_host_test"
    cmd = (
        "g++ -std=c++17 -O1 -g -Wall -Wextra -Werror "
        "-Wno-missing-field-initializers "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        "-I%s -I%s -I%s %s %s -o %s && timeout 60s %s"
        % (
            q(SRC), q(TESTS), q(json_inc),
            q(SRC / "hd_texture_core.cpp"),
            q(TESTS / "hd_texture_host_test.cpp"),
            q(exe), q(exe),
        )
    )
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", cmd],
                              capture_output=True, text=True, timeout=180)
    except subprocess.TimeoutExpired:
        print("TIMEOUT: hd_texture_host_test build/run exceeded 180s")
        return 124
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
