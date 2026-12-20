#!/usr/bin/env python3
"""Build and run the actual pinned SDK O2rArchive reader compatibility test.

Builds a host libzip from the cached libzip source tree and compiles the real
SDK O2rArchive.cpp/Archive.cpp against the pinned SDK tree.  Runs against the
archive produced by build_runtime_assets_host_test.py (work/store.o2r).
"""
from __future__ import annotations

import re
import shlex
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
FORK = REPO.parent / "sssv-native" / "libultraship-nx-fork"
TESTS = REPO / "switch" / "native" / "tests"
ROOT = REPO / "out" / "native" / "tests" / "o2r_sdk_reader"
ARCHIVE = REPO / "out" / "native" / "tests" / "runtime_assets" / "work" / "store.o2r"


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
           (deps / "libzip-src" / "CMakeLists.txt").is_file() and \
           (deps / "spdlog-src" / "include" / "spdlog" / "spdlog.h").is_file():
            return deps
    return None


def expected_sdk_pin() -> str | None:
    pins = (REPO / "switch" / "native" / "pins.cmake").read_text(encoding="utf-8")
    match = re.search(r'set\(SSSVNX_LUS_PIN\s+"([0-9a-f]{40})"', pins)
    return match.group(1) if match else None


def verify_fork_pin() -> str | None:
    pin = expected_sdk_pin()
    if pin is None:
        return "unable to read SSSVNX_LUS_PIN from pins.cmake"
    head = subprocess.run(["git", "-C", str(FORK), "rev-parse", "HEAD"],
                          capture_output=True, text=True)
    if head.returncode != 0 or head.stdout.strip() != pin:
        return f"SDK fork HEAD {head.stdout.strip()!r} != pinned {pin}"
    status = subprocess.run(
        ["git", "-C", str(FORK), "status", "--porcelain", "--untracked-files=all"],
        capture_output=True, text=True)
    if status.returncode != 0 or status.stdout.strip():
        return "SDK fork checkout is dirty against the pin"
    return None


def main() -> int:
    pin_error = verify_fork_pin()
    if pin_error:
        print(f"ERROR: {pin_error}", file=sys.stderr)
        return 1
    deps = find_deps()
    if deps is None:
        print("SKIP: cached SDK dependency sources not found under out/native")
        return 77
    if not ARCHIVE.is_file():
        print(f"SKIP: generated archive missing at {ARCHIVE}; run build_runtime_assets_host_test.py first")
        return 77
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    libzip_build = ROOT / "libzip-build"
    libzip_src = deps / "libzip-src"
    q = lambda p: shlex.quote(wsl_path(p))
    cfg = (
        f"cmake -S {q(libzip_src)} -B {q(libzip_build)} -DCMAKE_BUILD_TYPE=Release "
        "-DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF "
        "-DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF -DENABLE_OPENSSL=OFF "
        "-DENABLE_COMMONCRYPTO=OFF -DENABLE_BZIP2=OFF -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF "
        f"&& cmake --build {q(libzip_build)} -j4"
    )
    proc = subprocess.run(["wsl", "bash", "-lc", cfg], capture_output=True, text=True)
    if proc.returncode != 0:
        print(proc.stdout)
        print(proc.stderr, file=sys.stderr)
        return proc.returncode
    exe = ROOT / "o2r_sdk_reader_host_test"
    sources = [
        FORK / "src/ship/resource/archive/Archive.cpp",
        FORK / "src/ship/resource/archive/O2rArchive.cpp",
        FORK / "src/ship/utils/StrHash64.cpp",
        FORK / "src/ship/utils/binarytools/MemoryStream.cpp",
        FORK / "src/ship/utils/binarytools/BinaryReader.cpp",
        FORK / "src/ship/utils/binarytools/Stream.cpp",
        TESTS / "o2r_sdk_reader_host_test.cpp",
    ]
    missing_sources = [str(p) for p in sources if not p.is_file()]
    if missing_sources:
        print("ERROR: missing SDK reader test sources: " + ", ".join(missing_sources),
              file=sys.stderr)
        return 1
    with zipfile.ZipFile(ARCHIVE) as zf:
        entry_count = len(zf.namelist())
    includes = [
        FORK / "include",
        FORK / "src",
        deps / "nlohmann_json-src" / "include",
        deps / "spdlog-src" / "include",
        deps / "imgui-src",
        deps / "imgui-src" / "backends",
        deps / "tinyxml2-src",
        deps / "threadpool-src" / "include",
        deps / "monocypher-src" / "src",
        deps / "monocypher-src" / "src" / "optional",
        deps / "stb",
        deps / "libzip-src" / "lib",
        libzip_build,
        Path("C:/devkitPro/portlibs/switch/include"),
    ]
    cmd = (
        "g++ -std=c++20 -O1 -g -ffunction-sections -fdata-sections -w "
        "-DSPDLOG_HEADER_ONLY "
        + " ".join("-I" + q(p) for p in includes)
        + " " + " ".join(q(p) for p in sources)
        + f" -L{q(libzip_build / 'lib')} -Wl,-rpath,{q(libzip_build / 'lib')} -lzip -lz "
        + f"-Wl,--gc-sections -o {q(exe)} && {q(exe)} {q(ARCHIVE)} {entry_count}"
    )
    proc = subprocess.run(["wsl", "bash", "-lc", cmd], capture_output=True, text=True)
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
