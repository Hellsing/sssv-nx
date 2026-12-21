#!/usr/bin/env python3
"""Build and run the first-load water DMA host regression.

Compiles the real staged ssv/init.c consumer against the verified local ROM's
img_water slice, once with an adjacent canary and once with MSVC AddressSanitizer
on the real staged/pinned buffers/images.c globals. Everything is written under
out/native/tests/first_load_host; no ROM bytes are stored in the repository.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
ROM = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
PIN_COMMIT = sssv_pin(REPO)
ROM_SHA256 = "B125BF0D761547BA878E44EF83F9E1EC3F400DA7C46CF9A404B6CAEE6F9BA473"
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def parse_capacity(text: str, pattern: str, where: Path) -> int:
    m = re.search(pattern, text)
    if not m:
        raise SystemExit("capacity declaration not found in %s" % where)
    token = m.group(1).strip()
    return int(token, 0)


def asan_bin_dir() -> Path | None:
    roots = list(Path(r"C:\Program Files (x86)\Microsoft Visual Studio").glob(
        "*/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"))
    for root in roots:
        if (root / "clang_rt.asan_dynamic-x86_64.dll").is_file():
            return root
    return None


def compile_and_run(build: Path, name: str, asan: bool, common, sources, exe_path):
    obj_dir = build / name
    obj_dir.mkdir(parents=True, exist_ok=True)
    exe = obj_dir / ("first_load_host_test_%s.exe" % name)
    objects = []
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    asan_flags = ["/fsanitize=address", "/Zi", "/Od"] if asan else []
    for index, (src, extra) in enumerate(sources):
        obj = obj_dir / ("%s_%d.obj" % (name, index))
        cmd = ["cl", "/nologo", "/c"] + common + asan_flags + extra + [
            "/Fo:" + q(obj), q(src)]
        lines.append(" ".join(cmd))
        lines.append("if errorlevel 1 exit /b 1")
        objects.append(obj)
    link_cmd = ["cl", "/nologo"] + asan_flags + [
        "/Fe:" + q(exe)] + [q(o) for o in objects] + ["/link", "/OPT:REF"]
    lines.append(" ".join(link_cmd))
    lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")
    batch = obj_dir / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, encoding="utf-8", errors="replace")
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode, ""
    run_env = os.environ.copy()
    if asan:
        bin_dir = asan_bin_dir()
        if bin_dir is None:
            raise SystemExit("MSVC ASan runtime DLL directory not found")
        run_env["PATH"] = str(bin_dir) + os.pathsep + run_env.get("PATH", "")
    run = subprocess.run([str(exe)], cwd=str(REPO),
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, encoding="utf-8", errors="replace",
                         env=run_env)
    return run.returncode, run.stdout


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--rom", default=str(ROM))
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    rom = Path(args.rom).resolve()
    if not (sssv / "src.us").is_dir() or not rom.is_file():
        raise SystemExit("pinned sssv checkout or verified ROM missing")
    if hashlib.sha256(rom.read_bytes()).hexdigest().upper() != ROM_SHA256:
        raise SystemExit("verified ROM SHA-256 mismatch")

    root = REPO / "out" / "native" / "tests" / "first_load_host"
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)

    stage = root / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO), "--overlay2-linked"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    init_c = stage / "src.us" / "sssv" / "init.c"
    header = stage / "include" / "variables.us.h"
    staged_images = stage / "src.us" / "buffers" / "images.c"
    images_c = staged_images if staged_images.is_file() else (
        sssv / "src.us" / "buffers" / "images.c")

    header_capacity = parse_capacity(
        header.read_text(encoding="utf-8", errors="replace"),
        r"extern\s+u8\s+gWaterTextureBuffer\[([^]]+)\]",
        header)
    images_capacity = parse_capacity(
        images_c.read_text(encoding="utf-8", errors="replace"),
        r"u8\s+gWaterTextureBuffer\[([^]]+)\]",
        images_c)
    print("capacity header=%d images=%d images_source=%s" % (
        header_capacity, images_capacity, images_c.relative_to(REPO)
        if images_c.is_relative_to(REPO) else images_c))
    if header_capacity != images_capacity:
        print("FAIL: header and images.c gWaterTextureBuffer capacities disagree")
        return 1

    rom = Path(args.rom).resolve()
    with open(rom, "rb") as handle:
        handle.seek(0x5449C0)
        water = handle.read(0x2200)
    if len(water) != 0x2200:
        raise SystemExit("short img_water ROM slice")
    slice_c = root / "rom_water_slice.c"
    slice_c.write_text(
        "/* Generated at test time from the verified local ROM; not tracked. */\n"
        "const unsigned char g_rom_water_slice[0x2200] = {\n" +
        "".join("0x%02X,%s" % (b, "\n" if (i + 1) % 16 == 0 else "")
                for i, b in enumerate(water)) +
        "\n};\n", encoding="ascii")

    common = [
        "/std:c17", "/D_CRT_FUNCTIONS_REQUIRED=0",
        "/D__SWITCH__", "/D_LANGUAGE_C", "/D_FINALROM", "/DF3DEX_GBI",
        "/DWIN32", "/DSSSV", "/DVERSION_US", "/DNON_MATCHING", "/DAVOID_UB",
        "/I", q(stage / "include" / "2.0I"),
        "/I", q(stage / "include" / "2.0I" / "PR"),
        "/I", q(REPO / "switch" / "native" / "compat"),
        "/I", q(stage / "include"),
        "/I", q(sssv / "src.us"),
        "/I", q(sssv / "src.us" / "core"),
        "/I", q(sssv / "src.us" / "libultra" / "audio"),
        "/FI", q(REPO / "switch" / "native" / "compat" / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
        "/FI", q(REPO / "switch" / "native" / "compat" / "sssvnx_gbi_compat.h"),
    ]
    test_c = TESTS / "first_load_host_test.c"

    common_slice = [
        "/std:c17", "/D_CRT_FUNCTIONS_REQUIRED=0", "/DWIN32"]
    overall = 0
    canary_rc, canary_out = compile_and_run(
        root, "canary", False, common,
        [(init_c, ["/Gy", "/DSSSVNX_TEST_WATER_BYTES=%d" % images_capacity]),
         (test_c, ["/Gy", "/DSSSVNX_TEST_WATER_BYTES=%d" % images_capacity]),
         (slice_c, common_slice)],
        root / "canary.exe")
    print("--- canary exit=%d ---" % canary_rc)
    print(canary_out.rstrip())
    if canary_rc != 0 or "RESULT PASS" not in canary_out:
        overall = 1

    asan_rc, asan_out = compile_and_run(
        root, "asan", True, common,
        [(init_c, ["/DSSSVNX_TEST_WATER_BYTES=%d" % images_capacity]),
         (images_c, []),
         (test_c, ["/DFIRST_LOAD_ASAN",
                   "/DSSSVNX_TEST_WATER_BYTES=%d" % images_capacity]),
         (slice_c, common_slice)],
        root / "asan.exe")
    print("--- asan exit=%d ---" % asan_rc)
    print(asan_out.rstrip())
    if asan_rc != 0 or "RESULT PASS" not in asan_out:
        overall = 1
    return overall


if __name__ == "__main__":
    raise SystemExit(main())
