#!/usr/bin/env python3
"""Build and run the host regression for the LUS render-semantics fix.

Normal mode stages the pinned libultraship-nx tree with the checked-in
lus-native-render-fix.patch through switch/native/tools/stage_lus.py, compiles
the real patched include/fast/n64_rdp.h helper and processes the real patched
deko3d/OpenGL/DirectX/Metal shader templates with the real Prism processor
under WSL GCC ASan+UBSan.

--legacy-pinned builds the negative control against the untouched pinned
templates: it must reproduce the original opaque-fallback / hardcoded 8/256
and 0.19 defects (`NEGATIVE_CONTROL: PASS`).
"""

from __future__ import annotations

import argparse
import hashlib
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
PATCH_DIR = REPO / "switch" / "native" / "patches"
PIN = REPO.parent / "sssv-native" / "sssv"
LUS = REPO.parent / "sssv-native" / "libultraship-nx"
LUS_PIN = "90af8e5d52e0999048d5a24256c2d242e5a3a4bc"
TEST_SRC = TESTS / "lus_render_fix_host_test.cpp"
ISOLATION_PATCH = PATCH_DIR / "lus-native-uam-isolation.patch"
RENDER_PATCH = PATCH_DIR / "lus-native-render-fix.patch"
DEFAULT_ROOT = REPO / "out" / "native" / "tests" / "lus_render_fix_host"


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def wsl_path(path: Path) -> str:
    resolved = path.resolve()
    text = str(resolved)
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def find_prism(explicit: str | None) -> Path | None:
    if explicit:
        path = Path(explicit).resolve()
        return path if (path / "src" / "prism" / "processor.cpp").is_file() else None
    candidates = [REPO / "out" / "native" / "build-sssv-nx" / "_deps" / "prism-src"]
    candidates.extend(sorted((REPO / "out" / "native").glob(
        "build-*/_deps/prism-src")))
    for path in candidates:
        if (path / "src" / "prism" / "processor.cpp").is_file():
            return path.resolve()
    return None


def run_wsl(cmd: str) -> int:
    proc = subprocess.run(["wsl", "bash", "-lc", cmd],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace")
    if proc.stdout:
        print(proc.stdout, end="")
    return proc.returncode


def clean_dir(path: Path, allowed_parent: Path) -> None:
    if path == allowed_parent or not path.is_relative_to(allowed_parent):
        raise SystemExit("root must be a strict child of out/native/tests/")
    if path.exists():
        for attempt in range(5):
            try:
                shutil.rmtree(path)
                break
            except OSError:
                if attempt == 4:
                    raise
                time.sleep(0.2)
    path.mkdir(parents=True)


def make_spdlog_stub(root: Path) -> Path:
    include = root / "host_include"
    target = include / "spdlog" / "spdlog.h"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(
        "#pragma once\n"
        "#define SPDLOG_DEBUG(...) ((void)0)\n"
        "#define SPDLOG_INFO(...) ((void)0)\n"
        "#define SPDLOG_WARN(...) ((void)0)\n"
        "#define SPDLOG_ERROR(...) ((void)0)\n",
        encoding="utf-8", newline="\n")
    return include


def compile_and_run(root: Path, prism: Path, lus: Path, shader_root: Path,
                    legacy: bool) -> int:
    include = make_spdlog_stub(root)
    exe = root / ("legacy_control" if legacy else "lus_render_fix_host_test")
    obj_dir = root / "obj"
    obj_dir.mkdir(exist_ok=True)
    invoke_o = obj_dir / "invoke.o"
    flags = []
    if legacy:
        flags.append("-DLEGACY_PINNED_CONTROL")
    define_flags = " ".join(flags)
    prism_quoted = shlex.quote(wsl_path(prism))
    lus_quoted = shlex.quote(wsl_path(lus))
    test_quoted = shlex.quote(wsl_path(TEST_SRC))
    include_quoted = shlex.quote(wsl_path(include))
    invoke_quoted = shlex.quote(wsl_path(invoke_o))
    exe_quoted = shlex.quote(wsl_path(exe))
    shader_quoted = shlex.quote(wsl_path(shader_root))
    common = (
        f"-std=c++20 -O1 -g -fsanitize=address,undefined "
        f"-fno-omit-frame-pointer "
        f"-I{lus_quoted}/include -I{prism_quoted} -I{prism_quoted}/src "
        f"-I{prism_quoted}/lib -I{include_quoted} {define_flags}"
    )
    cmd = (
        "set -e && "
        f"gcc -std=c11 -O1 -g -c {prism_quoted}/src/prism/utils/invoke.c -o {invoke_quoted} && "
        f"g++ {common} "
        f"{prism_quoted}/src/prism/processor.cpp "
        f"{prism_quoted}/src/prism/ast.cpp "
        f"{prism_quoted}/src/prism/lexer.cpp "
        f"{prism_quoted}/src/prism/utils/gv.cpp "
        f"{test_quoted} {invoke_quoted} -o {exe_quoted} && "
        f"{exe_quoted} {shader_quoted}"
    )
    return run_wsl(cmd)


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--lus", default=str(LUS))
    parser.add_argument("--prism", default=None)
    parser.add_argument("--root", default=str(DEFAULT_ROOT))
    parser.add_argument("--legacy-pinned", action="store_true",
                        help="negative control against the untouched pinned templates")
    args = parser.parse_args(argv)

    lus = Path(args.lus).resolve()
    if not (lus / "src" / "fast" / "interpreter.cpp").is_file():
        raise SystemExit("pinned libultraship checkout missing: %s" % lus)
    head = subprocess.run(["git", "-C", str(lus), "rev-parse", "HEAD"],
                          capture_output=True, text=True)
    if head.returncode != 0 or head.stdout.strip() != LUS_PIN:
        raise SystemExit("pinned libultraship checkout is not at %s" % LUS_PIN)
    diff = subprocess.run(["git", "-C", str(lus), "diff", "--ignore-cr-at-eol",
                           "--quiet"])
    if diff.returncode != 0:
        raise SystemExit("pinned libultraship checkout has tracked modifications")

    prism = find_prism(args.prism)
    if prism is None:
        raise SystemExit("Prism source tree not found; pass --prism "
                         "(default out/native/build-sssv-nx/_deps/prism-src)")

    root = Path(args.root).resolve()
    tests_root = (REPO / "out" / "native" / "tests").resolve()
    clean_dir(root, tests_root)

    if args.legacy_pinned:
        shader_root = lus / "src" / "fast" / "shaders"
        rc = compile_and_run(root, prism, lus, shader_root, legacy=True)
        if rc != 0:
            print("legacy negative control FAILED", file=sys.stderr)
        return rc

    if not ISOLATION_PATCH.is_file():
        raise SystemExit("missing isolation patch: %s" % ISOLATION_PATCH)
    if not RENDER_PATCH.is_file():
        raise SystemExit("missing render patch: %s" % RENDER_PATCH)
    stage = root / "lus-stage"
    git_exe = shutil.which("git")
    if not git_exe:
        raise SystemExit("git executable not found on PATH")
    stage_cmd = [
        sys.executable, str(TOOLS / "stage_lus.py"),
        "--git", git_exe,
        "--lus", str(lus),
        "--stage", str(stage),
        "--lus-pin", LUS_PIN,
        "--isolation-patch", str(ISOLATION_PATCH),
        "--expected-isolation-sha256", sha256_file(ISOLATION_PATCH),
        "--render-patch", str(RENDER_PATCH),
        "--expected-render-sha256", sha256_file(RENDER_PATCH),
        "--quiet",
    ]
    proc = subprocess.run(stage_cmd, cwd=REPO, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True,
                          errors="replace")
    if proc.returncode != 0:
        print(proc.stdout, end="")
        print("stage_lus failed", file=sys.stderr)
        return proc.returncode

    staged_lus = stage / "libultraship-src"
    shader_root = staged_lus / "src" / "fast" / "shaders"
    return compile_and_run(root, prism, staged_lus, shader_root, legacy=False)


if __name__ == "__main__":
    raise SystemExit(main())
