#!/usr/bin/env python3
"""Build/run host test for the actual pinned SDK ControllerStick implementation.

Compiles the unchanged SDK ControllerStick.cpp (plus its mapping base classes)
against the pinned SDK headers and the cached host dependency headers from a
local native build, then runs the real deadzone/octagon processing with
ASan+UBSan where available.
"""
from __future__ import annotations

import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
FORK = REPO.parent / "sssv-native" / "libultraship-nx-fork"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "controller_stick_sdk"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def find_deps() -> Path | None:
    candidates = [REPO / "out" / "native" / "build-m04a-s56-audio" / "_deps"]
    candidates += sorted((REPO / "out" / "native").glob("build-*/_deps"))
    for deps in candidates:
        if (deps / "nlohmann_json-src" / "include" / "nlohmann" / "json.hpp").is_file() and \
           (deps / "spdlog-src" / "include" / "spdlog" / "spdlog.h").is_file() and \
           (deps / "imgui-src" / "imgui.h").is_file():
            return deps
    return None


def main() -> int:
    deps = find_deps()
    if deps is None:
        print("SKIP: cached SDK dependency headers not found under out/native")
        return 77
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    exe = ROOT / "controller_stick_sdk_host_test"
    q = lambda p: shlex.quote(wsl_path(p))
    sources = [
        FORK / "src/ship/controller/controldevice/controller/ControllerStick.cpp",
        FORK / "src/ship/controller/controldevice/controller/mapping/ControllerAxisDirectionMapping.cpp",
        FORK / "src/ship/controller/controldevice/controller/mapping/ControllerInputMapping.cpp",
        FORK / "src/ship/controller/controldevice/controller/mapping/ControllerMapping.cpp",
        TESTS / "controller_stick_sdk_host_test.cpp",
    ]
    includes = [
        FORK / "include",
        FORK / "src",
        deps / "nlohmann_json-src/include",
        deps / "spdlog-src/include",
        deps / "imgui-src",
        deps / "imgui-src/backends",
        deps / "tinyxml2-src",
        deps / "threadpool-src/include",
        deps / "monocypher-src/src",
        deps / "stb",
        Path("C:/devkitPro/portlibs/switch/include"),
    ]
    inc_flags = " ".join("-I" + q(p) for p in includes)
    src_flags = " ".join(q(p) for p in sources)
    cmd = (
        "g++ -std=c++20 -O1 -g -Wall -Wextra -ffunction-sections "
        "-fdata-sections -fsanitize=address,undefined -fno-sanitize=vptr "
        "-fno-sanitize-recover=undefined "
        "-DCVAR_PREFIX_CONTROLLERS='\"gControllers\"' "
        f"{inc_flags} {src_flags} -Wl,--gc-sections -o {q(exe)} "
        f"&& {q(exe)}"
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
