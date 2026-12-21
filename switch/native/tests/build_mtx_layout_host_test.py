#!/usr/bin/env python3
"""Build and run the ROM-free FracIntHelper layout and matrix regression.

Stages a fresh pinned source tree, extracts the real producer function bodies
from pinned core/mtx.c and the project gu_compat.c into producers.inc, extracts
the fixed-point decode loop from pinned libultraship Interpreter::GfxSpMatrix
and compiles switch/native/tests/mtx_layout_host_test.c/.cpp against the actual
staged include/structs.h and switch/native/src/gfx_translate.cpp.

Two MSVC variants are run: normal optimized canary and AddressSanitizer. All
build products stay under out/native/tests/mtx_layout_host. No ROM bytes are
embedded or committed.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
LUS = REPO.parent / "sssv-native" / "libultraship-nx-fork"
def _read_lus_pin() -> str:
    text = (REPO / "switch" / "native" / "pins.cmake").read_text(encoding="utf-8")
    match = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', text)
    if not match:
        raise SystemExit("SSSVNX_LUS_PIN missing from pins.cmake")
    return match.group(1)


LUS_PIN = _read_lus_pin()
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def active_toolset_bin_dir() -> Path | None:
    with tempfile.TemporaryDirectory() as tmp:
        batch = Path(tmp) / "toolset.bat"
        batch.write_text(
            "@echo off\r\ncall \"%s\" >nul\r\necho %%VCToolsInstallDir%%\r\n" % VCVARS,
            encoding="ascii")
        proc = subprocess.run(["cmd", "/c", str(batch)], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL, text=True,
                              encoding="utf-8", errors="replace", timeout=60)
        toolset = proc.stdout.splitlines()[-1].strip() if proc.stdout.strip() else ""
        if toolset:
            candidate = Path(toolset) / "bin" / "Hostx64" / "x64"
            if (candidate / "clang_rt.asan_dynamic-x86_64.dll").is_file():
                return candidate
    return None


def asan_bin_dir() -> Path | None:
    active = active_toolset_bin_dir()
    if active is not None:
        return active
    roots = []
    for pf in (os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
               os.environ.get("ProgramFiles", r"C:\Program Files")):
        base = Path(pf) / "Microsoft Visual Studio"
        if base.is_dir():
            roots.extend(base.glob("*/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"))
            roots.extend(base.glob("*/*/VC/Tools/MSVC/*/bin/Hostx64/x64"))
    for root in sorted(set(roots), reverse=True):
        if (root / "clang_rt.asan_dynamic-x86_64.dll").is_file():
            return root
    return None


def extract_function(text: str, signature: str, label: str) -> str:
    count = text.count(signature)
    if count != 1:
        raise SystemExit("expected one %s definition, found %d" % (label, count))
    start = text.index(signature)
    brace = text.find("{", start + len(signature) - 1)
    if brace == -1:
        raise SystemExit("missing opening brace for " + label)
    depth = 0
    state = "code"
    i = brace
    end = None
    while i < len(text):
        ch = text[i]
        nxt = text[i + 1] if i + 1 < len(text) else ""
        if state == "code":
            if ch == "/" and nxt == "/":
                state = "line"
                i += 2
                continue
            if ch == "/" and nxt == "*":
                state = "block"
                i += 2
                continue
            if ch == '"':
                state = "string"
            elif ch == "'":
                state = "char"
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        elif state == "line":
            if ch == "\n":
                state = "code"
        elif state == "block":
            if ch == "*" and nxt == "/":
                state = "code"
                i += 2
                continue
        elif state in ("string", "char"):
            if ch == "\\":
                i += 2
                continue
            if (state == "string" and ch == '"') or (
                    state == "char" and ch == "'"):
                state = "code"
        i += 1
    if end is None:
        raise SystemExit("unterminated function body for " + label)
    return text[start:end]


def extract_line(path: Path, needle: str, label: str) -> str:
    matches = [line for line in path.read_text(
        encoding="utf-8", errors="replace").splitlines()
        if needle in line and line.lstrip().startswith("#define")]
    if len(matches) != 1:
        raise SystemExit("expected one %s macro in %s, found %d" % (
            label, path, len(matches)))
    return matches[0] + "\n"


def extract_decode_block(lus: Path) -> str:
    interpreter = (lus / "src" / "fast" / "interpreter.cpp").read_text(
        encoding="utf-8", errors="replace")
    marker = "// Original GBI where fixed point matrices are used"
    if interpreter.count(marker) != 1:
        raise SystemExit("expected one fixed-point decode marker in interpreter.cpp")
    start = interpreter.index(marker) + len(marker)
    start = interpreter.index("for (int i = 0; i < 4; i++)", start)
    depth = 0
    seen_open = False
    end = None
    for i in range(start, len(interpreter)):
        if interpreter[i] == "{":
            depth += 1
            seen_open = True
        elif interpreter[i] == "}":
            depth -= 1
            if seen_open and depth == 0:
                end = i + 1
                break
    if end is None:
        raise SystemExit("unterminated fixed-point decode loop")
    block = interpreter[start:end]
    for needle in ("int_part = addr[", "frac_part = addr[",
                   "matrix[i][j] =", "matrix[i][j + 1] ="):
        if needle not in block:
            raise SystemExit("fixed-point decode loop drifted: " + needle)
    return block + "\n"


def build_inputs(stage: Path, sssv: Path, lus: Path, work: Path) -> None:
    gbi_path = stage / "include" / "2.0I" / "PR" / "gbi.h"
    gbi_text = gbi_path.read_text(encoding="utf-8", errors="replace")
    start_marker = "typedef s32\tMtx_t[4][4];"
    if gbi_text.count(start_marker) != 1:
        raise SystemExit("staged gbi.h did not carry the fixed Mtx_t width")
    start = gbi_text.index(start_marker)
    end_marker = "} Mtx;"
    end = gbi_text.find(end_marker, start)
    if end == -1:
        raise SystemExit("staged gbi.h Mtx union missing")
    matrix_types = gbi_text[start:end + len(end_marker)] + "\n"
    (work / "matrix_types.inc").write_text(matrix_types, encoding="utf-8")

    mtx_path = sssv / "src.us" / "core" / "mtx.c"
    mtx_text = mtx_path.read_text(encoding="utf-8", errors="replace")
    gu_path = REPO / "switch" / "native" / "src" / "gu_compat.c"
    gu_text = gu_path.read_text(encoding="utf-8", errors="replace")

    parts = [
        extract_line(stage / "include" / "common.h", "SQ(x)", "SQ"),
        extract_line(stage / "include" / "common.h", "SIN(x)", "SIN"),
        extract_line(stage / "include" / "common.h", "COS(x)", "COS"),
        extract_line(stage / "include" / "2.0I" / "PR" / "gu.h",
                     "FTOFIX32(x)", "FTOFIX32"),
        extract_function(gu_text, "void guMtxF2L(float mf[4][4], Mtx* m) {",
                         "guMtxF2L"),
        "\n\n",
        extract_function(gu_text, "void guMtxL2F(float mf[4][4], Mtx* m) {",
                         "guMtxL2F"),
        "\n\n",
        extract_function(
            mtx_text,
            "s32 func_80126388(u16 joint0, u16 joint1, s32 scaleX, s32 scaleZ, "
            "s32 scaleY, s16 centerScale, s16 roll, u8 mirror, u8 orientationMode, "
            "Mtx *mtx) {",
            "func_80126388"),
        "\n\n",
        extract_function(
            mtx_text,
            "s32 func_80127994(s32 vec0_x, s32 vec0_y, s32 vec0_z, Mtx *mtx) {",
            "func_80127994"),
        "\n\n",
        extract_function(
            mtx_text,
            "void build_ship_window_z_projection_matrix(Mtx *mtx, s16 zOffset) {",
            "build_ship_window_z_projection_matrix"),
        "\n\n",
        extract_function(
            mtx_text,
            "void build_ship_window_x_projection_matrix(Mtx *mtx, s16 xOffset) {",
            "build_ship_window_x_projection_matrix"),
        "\n",
    ]
    (work / "producers.inc").write_text("".join(parts), encoding="utf-8",
                                         newline="\n")
    (work / "decode.inc").write_text(extract_decode_block(lus),
                                     encoding="utf-8", newline="\n")
    shutil.copyfile(REPO / "switch" / "native" / "compat" / "PR" / "ultratypes.h",
                    work / "ultratypes.h")
    shutil.copyfile(stage / "include" / "structs.h", work / "structs.h")


def compile_and_run(root: Path, work: Path, stage: Path, variant: str) -> tuple[int, str]:
    obj_dir = root / variant
    obj_dir.mkdir(parents=True, exist_ok=True)
    exe = obj_dir / ("mtx_layout_host_test_%s.exe" % variant)
    asan = variant == "asan"
    asan_flags = ["/fsanitize=address", "/Zi", "/Od"] if asan else ["/O2"]
    c_obj = obj_dir / "mtx_layout_host_test_c.obj"
    cpp_obj = obj_dir / "mtx_layout_host_test_cpp.obj"
    gfx_obj = obj_dir / "gfx_translate.obj"
    includes = [
        "/I", q(work),
        "/I", q(REPO / "switch" / "native" / "compat"),
        "/I", q(REPO / "switch" / "native" / "compat" / "PR"),
        "/I", q(REPO / "switch" / "native" / "src"),
    ]
    defines = [
        "/D__SWITCH__", "/D_LANGUAGE_C", "/D_FINALROM", "/DF3DEX_GBI",
        "/DWIN32", "/DSSSV", "/DVERSION_US", "/DNON_MATCHING", "/DAVOID_UB",
    ]
    pdb = obj_dir / ("mtx_layout_host_test_%s.pdb" % variant)
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    fd_flag = "/Fd:" + q(pdb)
    c_cmd = (["cl", "/nologo", "/c", "/std:c17", "/W4", "/TC"] + asan_flags +
             defines + includes + [fd_flag, "/Fo:" + q(c_obj),
                                   q(TESTS / "mtx_layout_host_test.c")])
    lines += [" ".join(c_cmd), "if errorlevel 1 exit /b 1"]
    cpp_common = (["cl", "/nologo", "/c", "/std:c++17", "/EHsc", "/W4"] +
                  asan_flags + defines + includes + [fd_flag])
    gfx_cmd = cpp_common + ["/Fo:" + q(gfx_obj),
                            q(REPO / "switch" / "native" / "src" / "gfx_translate.cpp")]
    lines += [" ".join(gfx_cmd), "if errorlevel 1 exit /b 1"]
    test_cmd = cpp_common + ["/Fo:" + q(cpp_obj),
                             q(TESTS / "mtx_layout_host_test.cpp")]
    lines += [" ".join(test_cmd), "if errorlevel 1 exit /b 1"]
    link_cmd = (["cl", "/nologo"] + (["/fsanitize=address", "/Zi", "/Od"] if asan else []) +
                ["/Fe:" + q(exe), q(c_obj), q(cpp_obj), q(gfx_obj),
                 "/link", "/OPT:REF", "/PDB:" + q(pdb)])
    lines += [" ".join(link_cmd), "if errorlevel 1 exit /b 1", "exit /b 0"]
    batch = obj_dir / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    try:
        proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(obj_dir),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace",
                              timeout=180)
    except subprocess.TimeoutExpired as exc:
        return 1, (exc.stdout or "") + "\\ncompile timed out"
    if proc.returncode != 0:
        return proc.returncode, proc.stdout
    env = os.environ.copy()
    if asan:
        bin_dir = asan_bin_dir()
        if bin_dir is None:
            raise SystemExit("MSVC ASan runtime DLL directory not found")
        env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
    try:
        run = subprocess.run([str(exe)], cwd=str(REPO), stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True,
                             encoding="utf-8", errors="replace", env=env,
                             timeout=120)
    except subprocess.TimeoutExpired:
        return 1, "test execution timed out"
    return run.returncode, run.stdout


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--lus", default=str(LUS))
    parser.add_argument(
        "--root",
        default=str(REPO / "out" / "native" / "tests" / "mtx_layout_host"))
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    lus = Path(args.lus).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing: %s" % sssv)
    if not (lus / "src" / "fast" / "interpreter.cpp").is_file():
        raise SystemExit("pinned libultraship checkout missing: %s" % lus)
    head = subprocess.run(["git", "-C", str(sssv), "rev-parse", "HEAD"],
                          capture_output=True, text=True)
    if head.returncode != 0 or head.stdout.strip() != PIN_COMMIT:
        raise SystemExit("pinned sssv checkout is not at %s" % PIN_COMMIT)
    lus_head = subprocess.run(["git", "-C", str(lus), "rev-parse", "HEAD"],
                              capture_output=True, text=True)
    if lus_head.returncode != 0 or lus_head.stdout.strip() != LUS_PIN:
        raise SystemExit("pinned libultraship checkout is not at %s" % LUS_PIN)
    lus_diff = subprocess.run(["git", "-C", str(lus), "diff", "--ignore-cr-at-eol",
                               "--quiet"])
    if lus_diff.returncode != 0:
        raise SystemExit("pinned libultraship checkout has tracked modifications")
    root = Path(args.root).resolve()
    tests_root = (REPO / "out" / "native" / "tests").resolve()
    if (not root.is_relative_to(tests_root)) or root == tests_root:
        raise SystemExit("root must be a strict child of out/native/tests/")
    if root.exists():
        last_error = None
        for _ in range(20):
            try:
                shutil.rmtree(root)
                last_error = None
                break
            except PermissionError as exc:
                last_error = exc
                time.sleep(0.25)
        if last_error is not None:
            raise last_error
    root.mkdir(parents=True)
    stage = root / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode
    work = root / "work"
    work.mkdir()
    build_inputs(stage, sssv, lus, work)
    print("work inputs configured from staged structs.h "
          "(FracIntHelper/Pos) and pinned producers")
    overall = 0
    for variant in ("canary", "asan"):
        rc, out = compile_and_run(root, work, stage, variant)
        print("--- %s exit=%d ---" % (variant, rc))
        print(out.rstrip())
        if rc != 0 or "RESULT: PASS" not in out:
            overall = 1
    return overall


if __name__ == "__main__":
    raise SystemExit(main())
