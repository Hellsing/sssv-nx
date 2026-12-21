#!/usr/bin/env python3
"""Build and run the ROM-free fixed-point Pos layout host regression.

Stages a fresh pinned source tree (no ROM/assets required), extracts the real
staged/pinned spawn_animal, spawn_object, register_entity_collision,
update_entity_collision_grid and remove_collision_list bodies into a generated
consumer.inc, and compiles switch/native/tests/pos_layout_host_test.c against
the actual staged include/structs.h. Two MSVC variants are run:
  - canary: normal optimization with the test's guard-byte check;
  - asan: MSVC AddressSanitizer on the same real code.

All build products stay under out/native/tests/pos_layout_host. No ROM bytes
are embedded or committed.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
VCVARS = os.environ.get(
    "SSSVNX_VCVARS",
    r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC"
    r"\Auxiliary\Build\vcvars64.bat")


def q(path) -> str:
    return '"' + str(Path(path).resolve()).replace("\\", "/") + '"'


def sha256_text(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest().upper()


def asan_bin_dir() -> Path | None:
    roots = list(Path(r"C:\Program Files (x86)\Microsoft Visual Studio").glob(
        "*/BuildTools/VC/Tools/MSVC/*/bin/Hostx64/x64"))
    for root in roots:
        if (root / "clang_rt.asan_dynamic-x86_64.dll").is_file():
            return root
    return None


def read_source(stage: Path, sssv: Path, rel: str) -> tuple[str, str]:
    """Mirror CMake's sssvnx_stage_source: staged copy if present else pin."""
    staged = stage / rel
    if staged.is_file():
        return staged.read_text(encoding="utf-8", errors="replace"), \
            f"staged/{rel}"
    pinned = sssv / rel
    if not pinned.is_file():
        raise SystemExit("source file missing in stage and pin: " + rel)
    return pinned.read_text(encoding="utf-8", errors="replace"), \
        f"pin/{rel}"


def extract_function(text: str, signature: str, label: str) -> str:
    """Return exactly one brace-matched function definition for signature."""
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


def extract_between(text: str, start_marker: str, end_marker: str,
                    label: str) -> str:
    if text.count(start_marker) != 1 or text.count(end_marker) != 1:
        raise SystemExit("marker drift in " + label)
    start = text.index(start_marker)
    end = text.index(end_marker, start) + len(end_marker)
    return text[start:end]


def build_consumer(stage: Path, sssv: Path, consumer: Path) -> str:
    structs_path = stage / "include" / "structs.h"
    if not structs_path.is_file():
        raise SystemExit("staged include/structs.h missing")
    structs_text = structs_path.read_text(encoding="utf-8")
    if not structs_text:
        raise SystemExit("staged include/structs.h empty")

    common_text = (stage / "include" / "common.h").read_text(
        encoding="utf-8", errors="replace")
    keys = ("#define MOVEMENT_MODE_", "#define MOVEMENT_STATE_",
            "#define AI_FLAG_", "#define OB_TYPE_ANIMAL_OFFSET ")
    flags = "".join(line for line in common_text.splitlines(True)
                    if line.startswith(keys))
    required_macros = (
        "MOVEMENT_MODE_DELETED", "MOVEMENT_MODE_NORMAL",
        "MOVEMENT_MODE_INJURED", "MOVEMENT_MODE_DEACTIVATED",
        "MOVEMENT_STATE_GROUND", "MOVEMENT_STATE_AIRBORNE",
        "AI_FLAG_CAN_ATTACK", "AI_FLAG_AVOID_NEUTRAL_ANIMALS",
        "AI_FLAG_CAN_FLEE", "AI_FLAG_HERD_OR_FOLLOW",
        "AI_FLAG_COLLIDE_WITH_STATIC", "AI_FLAG_ALLOW_STEEP_NAVIGATION",
        "AI_FLAG_SCRIPTED_PLAYER_ENGAGEMENT", "OB_TYPE_ANIMAL_OFFSET",
    )
    for macro in required_macros:
        if ("#define " + macro) not in flags:
            raise SystemExit("staged common.h missing macro " + macro)

    variables_path = stage / "include" / "variables.us.h"
    variables_lines = variables_path.read_text(
        encoding="utf-8", errors="replace").splitlines()
    if len(variables_lines) < 452:
        raise SystemExit("staged variables.us.h shorter than expected")
    block = variables_lines[441:452]
    if "D_803D5520" not in block[0] or "gNumAnimalsInLevel" not in block[-1]:
        raise SystemExit("staged variables.us.h layout drift at lines 442-452")
    variables = "\n".join(line.replace("extern ", "", 1) if line.startswith(
        "extern ") else line for line in block) + "\n"

    collist_text, collist_src = read_source(
        stage, sssv, "src.us/sssv/collist2.c")
    objects_text, objects_src = read_source(
        stage, sssv, "src.us/sssv/objects.c")
    overlay_text, overlay_src = read_source(
        stage, sssv, "src.us/overlay2_6D9330.c")

    grid_globals = extract_between(
        collist_text, "CollisionNode gCollisionGridHeads[40];",
        "static Entity *D_803DA2F4;", "collist2 grid globals")
    grid_functions = [
        extract_function(collist_text,
                         "void update_entity_collision_grid(Entity *arg0) {",
                         "update_entity_collision_grid"),
        extract_function(collist_text,
                         "void remove_collision_list(Entity *arg0) {",
                         "remove_collision_list"),
        extract_function(collist_text,
                         "void register_entity_collision(Entity *arg0) {",
                         "register_entity_collision"),
    ]
    spawn_animal_fn = extract_function(
        overlay_text,
        "Animal2 *spawn_animal(s16 arg0, s16 arg1, s16 arg2, s16 rotation, "
        "s16 health, s16 id, s8 arg6) {",
        "spawn_animal")
    spawn_object_fn = extract_function(
        objects_text,
        "Entity *spawn_object(u8 id, s16 x, s16 z, s16 y, s32 xVel, s32 zVel, "
        "s32 yVel, s16 zRotation, s16 yRotation, u16 scale) {",
        "spawn_object")

    parts = [
        "/* Generated by build_pos_layout_host_test.py; not tracked. */\n",
        "/* staged include/structs.h SHA-256 %s */\n" % sha256_text(structs_text),
        "/* collist2=%s objects=%s overlay2=%s */\n" % (
            collist_src, objects_src, overlay_src),
        flags,
        variables,
        grid_globals,
        "\n",
        "void remove_collision_list(Entity *arg0);\n",
        "\n".join(grid_functions),
        "\n\n",
        spawn_animal_fn,
        "\n\n",
        spawn_object_fn,
        "\n",
    ]
    text = "".join(parts)
    consumer.write_text(text, encoding="utf-8", newline="\n")
    return text


def compile_and_run(root: Path, work: Path, variant: str, stage: Path,
                    common_flags: list[str]) -> tuple[int, str]:
    obj_dir = root / variant
    obj_dir.mkdir(parents=True, exist_ok=True)
    exe = obj_dir / ("pos_layout_host_test_%s.exe" % variant)
    asan = variant == "asan"
    defines = ["/DPOS_LAYOUT_ASAN"] if asan else ["/DPOS_LAYOUT_CANARY"]
    asan_flags = ["/fsanitize=address", "/Zi", "/Od"] if asan else []
    obj = obj_dir / "pos_layout_host_test.obj"
    lines = ["@echo off", 'call "%s" >nul' % VCVARS]
    cmd = (["cl", "/nologo", "/c", "/std:c17", "/W4", "/TC"] + common_flags +
           defines + asan_flags + ["/I", q(work), "/I", q(stage / "include"),
                                   "/I", q(REPO / "switch" / "native" / "compat" / "PR"),
                                   "/Fd:" + q(obj_dir / "vc140.pdb"),
                                   "/Fo:" + q(obj),
                                   q(TESTS / "pos_layout_host_test.c")])
    lines.append(" ".join(cmd))
    lines.append("if errorlevel 1 exit /b 1")
    pdb = obj_dir / ("pos_layout_host_test_%s.pdb" % variant)
    link = (["cl", "/nologo"] + asan_flags + ["/Fe:" + q(exe), q(obj),
            "/link", "/OPT:REF", "/PDB:" + q(pdb)])
    lines.append(" ".join(link))
    lines.append("if errorlevel 1 exit /b 1")
    lines.append("exit /b 0")
    batch = obj_dir / "build.bat"
    batch.write_text("\r\n".join(lines) + "\r\n", encoding="ascii")
    proc = subprocess.run(["cmd", "/c", str(batch)], cwd=str(obj_dir),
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
                         stderr=subprocess.STDOUT, text=True,
                         encoding="utf-8", errors="replace", env=env)
    return run.returncode, run.stdout


def main(argv=None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--sssv", default=str(PIN))
    parser.add_argument(
        "--root",
        default=str(REPO / "out" / "native" / "tests" / "pos_layout_host"))
    args = parser.parse_args(argv)
    sssv = Path(args.sssv).resolve()
    if not (sssv / "src.us").is_dir():
        raise SystemExit("pinned sssv checkout missing: %s" % sssv)
    root = Path(args.root).resolve()
    tests_root = (REPO / "out" / "native" / "tests").resolve()
    if (not root.is_relative_to(tests_root)) or root == tests_root:
        raise SystemExit("root must be a strict child of out/native/tests/")
    if root.exists():
        shutil.rmtree(root)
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
    consumer_text = build_consumer(stage, sssv, work / "consumer.inc")
    print("consumer bytes=%d sha256=%s" % (
        len(consumer_text), sha256_text(consumer_text)))
    common_flags = [
        "/D__SWITCH__", "/D_LANGUAGE_C", "/D_FINALROM", "/DF3DEX_GBI",
        "/DWIN32", "/DSSSV", "/DVERSION_US", "/DNON_MATCHING", "/DAVOID_UB",
    ]
    overall = 0
    for variant in ("canary", "asan"):
        rc, out = compile_and_run(root, work, variant, stage, common_flags)
        print("--- %s exit=%d ---" % (variant, rc))
        print(out.rstrip())
        if rc != 0 or "RESULT PASS" not in out:
            overall = 1
    return overall


if __name__ == "__main__":
    raise SystemExit(main())
