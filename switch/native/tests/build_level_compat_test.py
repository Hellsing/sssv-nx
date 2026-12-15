#!/usr/bin/env python3
"""Build and run the synthetic level-data boundary host regression."""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
TESTS = REPO / "switch" / "native" / "tests"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def asan_bin_dir() -> Path | None:
    roots = list(Path(r"C:\Program Files (x86)\Microsoft Visual Studio").glob(
        "*/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"))
    for root in roots:
        if (root / "clang_rt.asan_dynamic-x86_64.dll").is_file():
            return root
    return None


def run_variant(root: Path, name: str, asan: bool) -> tuple[int, str]:
    obj_dir = root / name
    obj_dir.mkdir(parents=True, exist_ok=True)
    exe = obj_dir / ("level_compat_test_%s.exe" % name)
    flags = ["/fsanitize=address", "/Zi", "/Od"] if asan else []
    objects = []
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    jobs = [
        (SRC / "level_compat.c", "compat", ["/std:c17"]),
        (TESTS / "level_compat_test.cpp", "test", ["/std:c++17", "/EHsc"]),
    ]
    for src, tag, std in jobs:
        obj = obj_dir / ("%s.obj" % tag)
        cmd = (["cl", "/nologo", "/c", "/W4"] + flags + std +
               ["/I", q(SRC), "/I", q(COMPAT), "/Fo:" + q(obj), q(src)])
        lines.append(" ".join(cmd))
        lines.append("if errorlevel 1 exit /b 1")
        objects.append(obj)
    lines.append(" ".join(["cl", "/nologo"] + flags + ["/Fe:" + q(exe)] +
                          [q(o) for o in objects] + ["/link", "/OPT:REF"]))
    lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")
    batch = obj_dir / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="utf-8", errors="replace")
    if proc.returncode != 0:
        return proc.returncode, proc.stdout
    env = os.environ.copy()
    if asan:
        bin_dir = asan_bin_dir()
        if bin_dir is None:
            raise SystemExit("MSVC ASan runtime DLL directory not found")
        env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
    run = subprocess.run([str(exe)], cwd=str(REPO), stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                         errors="replace", env=env)
    return run.returncode, run.stdout


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", default=str(REPO / "out" / "native" / "tests" / "level_compat"))
    parser.add_argument("--mode", choices=["canary", "asan", "both"], default="both")
    args = parser.parse_args(argv)
    root = Path(args.root).resolve()
    out_root = (REPO / "out").resolve()
    if root == out_root or not root.is_relative_to(out_root):
        raise SystemExit("--root must stay inside %s (got %s)" % (out_root, root))
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)
    variants = [("canary", False), ("asan", True)]
    if args.mode != "both":
        variants = [v for v in variants if v[0] == args.mode]
    overall = 0
    for name, asan in variants:
        rc, out = run_variant(root, name, asan)
        print("--- %s exit=%d ---" % (name, rc))
        print(out.rstrip())
        if rc != 0 or "RESULT PASS" not in out:
            overall = 1
    return overall


if __name__ == "__main__":
    raise SystemExit(main())
