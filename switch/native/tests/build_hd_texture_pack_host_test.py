#!/usr/bin/env python3
"""Build/run the real-packed HD core validation with pinned stb_image.

The converted local pack is read from --pack (default:
out/native/evidence/session64/hd-pack). If it is absent the test exits 77.
No ROM data or game assets are committed; the pack stays under out/.
"""
from __future__ import annotations

import argparse
import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "hd_texture_pack"
DEFAULT_PACK = REPO / "out" / "native" / "evidence" / "session64" / "hd-pack"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def q(path: Path) -> str:
    return shlex.quote(wsl_path(path))


def find_cached(pattern: str, file: str) -> Path | None:
    for base in sorted((REPO / "out" / "native").glob(pattern)):
        if (base / file).is_file():
            return base
    return None


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--pack", type=Path, default=DEFAULT_PACK)
    args = parser.parse_args()
    pack = args.pack.resolve()
    if not (pack / "manifest.json").is_file():
        print(f"SKIP: converted HD pack not present at {pack}")
        return 77
    json_inc = find_cached("build-*/_deps/nlohmann_json-src", "include/nlohmann/json.hpp")
    if json_inc is not None:
        json_inc = json_inc / "include"
    stb_inc = find_cached("build-*/_deps/stb", "stb_image.h")
    if json_inc is None or stb_inc is None:
        print("SKIP: cached nlohmann/json or stb_image headers not found under out/native")
        return 77
    ROOT.mkdir(parents=True, exist_ok=True)
    exe = ROOT / "hd_texture_pack_host_test"
    cmd = (
        "g++ -std=c++17 -O1 -g -Wall -Wextra -Wno-unused-function "
        "-Wno-missing-field-initializers -fsanitize=address,undefined "
        "-fno-sanitize-recover=undefined "
        "-I%s -I%s -I%s -I%s %s %s -o %s && timeout 120s %s %s"
        % (
            q(SRC), q(TESTS), q(json_inc), q(stb_inc),
            q(SRC / "hd_texture_core.cpp"),
            q(TESTS / "hd_texture_pack_host_test.cpp"),
            q(exe), q(exe), q(pack),
        )
    )
    proc = subprocess.run(["wsl", "bash", "-lc", cmd],
                          capture_output=True, text=True, timeout=240)
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
