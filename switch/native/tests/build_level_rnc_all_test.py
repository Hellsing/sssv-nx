#!/usr/bin/env python3
"""Verify the staged bounded RNC decoder against all verified ROM level/texture streams.

Stages the pinned sources, generates a temporary corpus (compressed blobs and
independent Python rncu hashes) under out/, compiles the real staged rnc.c and
the C corpus harness, and runs canary/ASan variants. No ROM bytes are committed.
"""

from __future__ import annotations

import argparse
import contextlib
import hashlib
import importlib.util
import io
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
ROM_XXH3_64 = "912A068AADB0D0C5"
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def run(args, **kwargs):
    proc = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, **kwargs)
    if proc.returncode != 0:
        raise SystemExit("command failed (%d): %s\n%s" %
                         (proc.returncode, " ".join(map(str, args)), proc.stdout))
    return proc


def fnv1a64(data: bytes) -> int:
    h = 0xCBF29CE484222325
    for b in data:
        h ^= b
        h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def parse_segments(path: Path) -> dict[str, int]:
    values = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        m = re.match(r"\s*\.set\s+([A-Za-z0-9_]+),\s*(0x[0-9A-Fa-f]+)", line)
        if m:
            values[m.group(1)] = int(m.group(2), 16)
    return values


def parse_pairs(source: str, table: str) -> list[tuple[str, str]]:
    m = re.search(r"static u8 \*" + table + r"\[[^\]]*\]\s*=\s*\{(.*?)\};",
                  source, re.S)
    if not m:
        raise SystemExit("table not found: " + table)
    body = re.sub(r"//[^\n]*", "", m.group(1))
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    items = re.findall(r"_([A-Za-z0-9_]+?)SegmentRom(?:Start|End)", body)
    if len(items) % 2:
        raise SystemExit("odd pointer entries in " + table)
    return [(items[i], items[i + 1]) for i in range(0, len(items), 2)]


def asan_bin_dir() -> Path | None:
    roots = list(Path(r"C:\Program Files (x86)\Microsoft Visual Studio").glob(
        "*/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"))
    for root in roots:
        if (root / "clang_rt.asan_dynamic-x86_64.dll").is_file():
            return root
    return None


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument("--rom", default=str(ROM))
    parser.add_argument("--root", default=str(REPO / "out" / "native" / "tests" / "level_rnc_all"))
    parser.add_argument("--mode", choices=["canary", "asan", "both"], default="both")
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    rom_path = Path(args.rom).resolve()
    rom = rom_path.read_bytes()
    if hashlib.sha256(rom).hexdigest().upper() != ROM_SHA256:
        raise SystemExit("verified ROM SHA-256 mismatch")
    root = Path(args.root).resolve()
    out_root = (REPO / "out").resolve()
    if root == out_root or not root.is_relative_to(out_root):
        raise SystemExit("--root must stay inside %s (got %s)" % (out_root, root))
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)

    stage = root / "stage"
    run([sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(sssv), "--stage", str(stage),
         "--pin", PIN_COMMIT, "--repo", str(REPO), "--overlay2-linked"])
    rom_stage = root / "rom_stage"
    run([sys.executable, str(TOOLS / "gen_rom_segments.py"),
         "--sssv", str(sssv), "--rom", str(rom_path),
         "--out-dir", str(rom_stage), "--all-images", "--overlay2-linked",
         "--expected-sha256", ROM_SHA256, "--expected-xxh3", ROM_XXH3_64])
    values = parse_segments(rom_stage / "sssvnx_rom_segments.s")
    source = (sssv / "src.us" / "overlay2_72C680.c").read_text()

    spec = importlib.util.spec_from_file_location("rncu_all", sssv / "tools" / "rncu.py")
    rncu = importlib.util.module_from_spec(spec)
    with contextlib.redirect_stdout(io.StringIO()):
        spec.loader.exec_module(rncu)

    def ref_unpack(chunk: bytes) -> bytes:
        with contextlib.redirect_stdout(io.StringIO()):
            out = bytes(rncu.RncUnpackerMethod1(chunk).unpack())
        usize = int.from_bytes(chunk[4:8], "big")
        if len(out) != usize:
            raise ValueError("rncu usize mismatch")
        return out

    blobs: list[bytes] = []
    blob_labels: list[str] = []
    seen_blobs: set[bytes] = set()
    seen_segments: set[tuple[int, int]] = set()

    def add_blob(blob: bytes, label: str, allow_empty: bool = False) -> None:
        if len(blob) < 18 or blob[:3] != b"RNC":
            return
        if blob[3] != 1:
            raise SystemExit("unexpected RNC method %d in %s" % (blob[3], label))
        csize = int.from_bytes(blob[8:12], "big")
        if 18 + csize != len(blob):
            raise SystemExit("RNC blob framing mismatch in %s" % label)
        usize = int.from_bytes(blob[4:8], "big")
        if usize == 0 and allow_empty:
            return
        if usize == 0 or usize > 0x40000:
            raise SystemExit("RNC usize out of range in %s" % label)
        if blob not in seen_blobs:
            seen_blobs.add(blob)
            blobs.append(blob)
            blob_labels.append(label)

    def add_segment(name: str, label: str) -> bytes | None:
        sa = values.get("_" + name + "SegmentRomStart")
        sb = values.get("_" + name + "SegmentRomEnd")
        if sa is None or sb is None:
            raise SystemExit("missing segment symbols: " + name)
        if (sa, sb) in seen_segments:
            return None
        seen_segments.add((sa, sb))
        blob = rom[sa:sb]
        return blob

    levels = parse_pairs(source, "levelData")
    if len(levels) != 36:
        raise SystemExit("expected 36 level pairs, got %d" % len(levels))
    level_outer_count = 0
    level_inner_count = 0
    for name, endname in levels:
        blob = add_segment(name, "level " + name)
        if blob is None:
            continue
        if len(blob) < 18 or blob[:3] != b"RNC":
            raise SystemExit("level outer is not RNC: " + name)
        csize = int.from_bytes(blob[8:12], "big")
        if 18 + csize > len(blob):
            raise SystemExit("level outer csize past segment: " + name)
        outer = blob[:18 + csize]
        add_blob(outer, "outer " + name)
        level_outer_count += 1
        stream = ref_unpack(outer)
        p = 0
        while p < len(stream):
            tag = stream[p]
            p += 1
            if tag == 3:
                break
            if stream[p:p + 3] == b"RNC":
                inner_usize = int.from_bytes(stream[p + 4:p + 8], "big")
                inner_csize = int.from_bytes(stream[p + 8:p + 12], "big")
                chunk = stream[p:p + 18 + inner_csize]
                if len(chunk) != 18 + inner_csize:
                    raise SystemExit("truncated inner stream: %s tag %d" % (name, tag))
                add_blob(chunk, "inner %s tag %d" % (name, tag))
                level_inner_count += 1
                p += 18 + inner_csize
            else:
                n = int.from_bytes(stream[p:p + 4], "big")
                p += 4 + n

    texture_tables = (
        "biomeRgba16MipmapTextures",
        "biomeIa16MipmapTextures",
        "biomeRgba16Textures",
        "levelRgba16MipmapTextures",
        "levelRgba16Textures",
    )
    texture_cases = 0
    texture_skipped_non_rnc = 0
    for table in texture_tables:
        for name, endname in parse_pairs(source, table):
            blob = add_segment(name, table + " " + name)
            if blob is None:
                continue
            if blob[:3] != b"RNC":
                texture_skipped_non_rnc += 1
                continue
            csize = int.from_bytes(blob[8:12], "big")
            if 18 + csize > len(blob):
                raise SystemExit("texture csize past segment: " + name)
            add_blob(blob[:18 + csize], "texture " + table + " " + name,
                     allow_empty=True)
            texture_cases += 1

    for extra_name in ("model_collision_rnc",):
        blob = add_segment(extra_name, extra_name)
        if blob is not None and blob[:3] == b"RNC":
            csize = int.from_bytes(blob[8:12], "big")
            add_blob(blob[:18 + csize], extra_name)

    if level_outer_count != 36:
        raise SystemExit("level outer count %d" % level_outer_count)
    if level_inner_count < 36 * 14:
        raise SystemExit("unexpectedly few inner streams: %d" % level_inner_count)
    if not blobs:
        raise SystemExit("empty RNC corpus")

    corpus_path = root / "rnc_corpus.bin"
    cases = []
    offset = 0
    with corpus_path.open("wb") as handle:
        for blob, label in zip(blobs, blob_labels):
            out = ref_unpack(blob)
            cases.append((offset, len(blob), len(out), fnv1a64(out), label))
            handle.write(blob)
            offset += len(blob)
    lines = [
        "/* Generated at test time from the verified local ROM; not tracked. */",
        "#ifndef RNC_CASES_H",
        "#define RNC_CASES_H",
        "#include <stdint.h>",
        "#include <stddef.h>",
        "typedef struct { uint32_t offset; uint32_t comp_len; uint32_t usize; uint64_t fnv; const char *label; } RncCase;",
        "static const RncCase kRncCases[%d] = {" % len(cases),
    ]
    for off, comp_len, usize, fnv, label in cases:
        esc = label.replace("\\", "\\\\").replace('"', '\\"')
        lines.append('  {0x%Xu, %du, %du, 0x%016XULL, "%s"},' %
                     (off, comp_len, usize, fnv, esc))
    lines.append("};")
    lines.append("static const size_t kRncCaseCount = %d;" % len(cases))
    lines.append("#endif")
    (root / "rnc_cases.h").write_text("\n".join(lines) + "\n", encoding="ascii")
    print("RNC corpus: outer=%d inner=%d textures=%u (non-rnc skipped=%d) unique=%d bytes=%d" % (
        level_outer_count, level_inner_count, texture_cases,
        texture_skipped_non_rnc, len(cases), offset))

    includes = [
        "/I", q(stage / "include" / "2.0I"),
        "/I", q(stage / "include" / "2.0I" / "PR"),
        "/I", q(REPO / "switch" / "native" / "compat"),
        "/I", q(stage / "include"),
        "/I", q(sssv / "src.us"),
        "/I", q(sssv / "src.us" / "core"),
        "/I", q(sssv / "src.us" / "libultra" / "audio"),
    ]
    game_defs = [
        "/D_CRT_FUNCTIONS_REQUIRED=0", "/D__SWITCH__", "/D_LANGUAGE_C",
        "/D_FINALROM", "/DF3DEX_GBI", "/DWIN32", "/DSSSV", "/DVERSION_US",
        "/DNON_MATCHING", "/DAVOID_UB",
    ]
    forced = [
        "/FI", q(REPO / "switch" / "native" / "compat" / "PR" / "ultratypes.h"),
        "/FI", q(TESTS / "host_msvc_compat.h"),
        "/FI", q(REPO / "switch" / "native" / "compat" / "sssvnx_gbi_compat.h"),
    ]
    variants = [("canary", False), ("asan", True)]
    if args.mode != "both":
        variants = [v for v in variants if v[0] == args.mode]
    overall = 0
    for name, asan in variants:
        obj_dir = root / name
        obj_dir.mkdir(parents=True, exist_ok=True)
        exe = obj_dir / ("level_rnc_host_test_%s.exe" % name)
        sanitize = ["/fsanitize=address", "/Zi", "/Od"] if asan else []
        rnc_obj = obj_dir / "rnc.obj"
        test_obj = obj_dir / "test.obj"
        rnc_cmd = (["cl", "/nologo", "/c", "/std:c17", "/Gy"] + sanitize +
                   game_defs + includes + forced +
                   ["/Fo:" + q(rnc_obj), q(stage / "src.us" / "core" / "rnc.c")])
        test_cmd = (["cl", "/nologo", "/c", "/std:c17", "/Gy"] + sanitize +
                    ["/I", q(REPO / "switch" / "native" / "compat"),
                     "/I", q(root), "/Fo:" + q(test_obj),
                     q(TESTS / "level_rnc_host_test.c")])
        lines = ["@echo off", 'call "%s" >nul' % VCVARS]
        for cmd in (rnc_cmd, test_cmd):
            lines.append(" ".join(cmd))
            lines.append("if errorlevel 1 exit /b 1")
        lines.append(" ".join(["cl", "/nologo"] + sanitize +
                              ["/Fe:" + q(exe), q(rnc_obj), q(test_obj),
                               "/link", "/OPT:REF"]))
        lines.append("if errorlevel 1 exit /b 1")
        lines.append("exit /b 0")
        batch = obj_dir / "build.bat"
        batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
        proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(REPO),
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, encoding="utf-8", errors="replace")
        print("--- %s build exit=%d ---" % (name, proc.returncode))
        if proc.returncode != 0:
            print(proc.stdout)
            overall = 1
            continue
        env = os.environ.copy()
        if asan:
            bin_dir = asan_bin_dir()
            if bin_dir is None:
                raise SystemExit("MSVC ASan runtime DLL directory not found")
            env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
        run_proc = subprocess.run([str(exe), str(corpus_path)], cwd=str(REPO),
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  text=True, encoding="utf-8", errors="replace",
                                  env=env)
        print("--- %s run exit=%d ---" % (name, run_proc.returncode))
        print(run_proc.stdout.rstrip())
        if run_proc.returncode != 0 or "RESULT PASS" not in run_proc.stdout:
            overall = 1
    return overall


if __name__ == "__main__":
    raise SystemExit(main())
