#!/usr/bin/env python3
"""Build and run the SSSV-NX starfield/guRandom host regression.

Extracts the real pinned generator/projection/cache function bodies (no ROM
bytes, no copied implementation) and compiles them against the production
gu_compat.c and staged 2.0I headers with WSL GCC ASan+UBSan.
"""
from __future__ import annotations

import argparse
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
TOOLS = REPO / "switch" / "native" / "tools"
TESTS = REPO / "switch" / "native" / "tests"
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
LUS = REPO.parent / "sssv-native" / "libultraship-nx-fork"


def _read_lus_pin() -> str:
    text = (REPO / "switch" / "native" / "pins.cmake").read_text(encoding="utf-8")
    m = re.search(r'set\(SSSVNX_LUS_PIN "([0-9a-f]{40})"', text)
    if not m:
        raise SystemExit("SSSVNX_LUS_PIN missing from pins.cmake")
    return m.group(1)


LUS_PIN = _read_lus_pin()


def wsl_path(path: Path) -> str:
    resolved = path.resolve()
    text = str(resolved)
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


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
                state = "line"; i += 2; continue
            if ch == "/" and nxt == "*":
                state = "block"; i += 2; continue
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
                state = "code"; i += 2; continue
        elif state in ("string", "char"):
            if ch == "\\":
                i += 2; continue
            if (state == "string" and ch == '"') or (state == "char" and ch == "'"):
                state = "code"
        i += 1
    if end is None:
        raise SystemExit("unterminated body for " + label)
    return text[start:end]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=str(REPO / "out" / "native" / "tests" / "starfield_host"))
    args = ap.parse_args()
    root = Path(args.root).resolve()
    tests_root = (REPO / "out" / "native" / "tests").resolve()
    if root != tests_root and tests_root not in root.parents:
        raise SystemExit("--root must be under %s (got %s)" % (tests_root, root))
    if root.exists():
        shutil.rmtree(root)
    root.mkdir(parents=True)
    stage = root / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(stage), "--pin", PIN_COMMIT,
         "--repo", str(REPO), "--overlay2-linked"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    starfield = (PIN / "src.us" / "sssv" / "starfield.c").read_text(encoding="utf-8")
    billboards = (PIN / "src.us" / "sssv" / "billboards.c").read_text(encoding="utf-8")
    macros = []
    for needle in ("#define MTX_INTPART_PACK", "#define MTX_FRACPART_PACK"):
        lines = [ln for ln in billboards.splitlines() if ln.startswith(needle)]
        if len(lines) != 1:
            raise SystemExit("missing/duplicate macro: " + needle)
        macros.append(lines[0] + "\n")
    parts = [
        "".join(macros),
        extract_function(starfield, "void func_802B3FAC_6C565C(void) {",
                         "func_802B3FAC_6C565C"),
        "\n\n",
        extract_function(starfield,
                         "void draw_star_billboard_texrect(Gfx **dl, s32 arg1, "
                         "s32 arg2, s32 arg3, s16 arg4, s16 arg5, s32 arg6) {",
                         "draw_star_billboard_texrect"),
        "\n\n",
        extract_function(starfield, "void func_802B4148_6C57F8(Gfx **dl) {",
                         "func_802B4148_6C57F8"),
        "\n\n",
        extract_function(billboards,
                         "void update_billboard_projection_cache(void) {",
                         "update_billboard_projection_cache"),
        "\n",
    ]
    (root / "starfield_producers.inc").write_text("".join(parts), encoding="utf-8")

    build_sh = root / "build.sh"
    build_sh.write_text(
        "set -e\n"
        "root=" + shlex.quote(wsl_path(REPO)) + "\n"
        "stage=" + shlex.quote(wsl_path(stage)) + "\n"
        "compat=\"$root/switch/native/compat\"\n"
        "src=\"$root/switch/native/src\"\n"
        "tests=\"$root/switch/native/tests\"\n"
        "work=" + shlex.quote(wsl_path(root)) + "\n"
        "cd \"$work\"\n"
        "cflags=(-std=c17 -O1 -g -Wall -Wextra -Werror -Wno-unused-variable -fwrapv "
        "-fsanitize=address,undefined -fno-sanitize-recover=undefined "
        "-fno-omit-frame-pointer)\n"
        "defs=(-D__SWITCH__ -D_LANGUAGE_C -D_FINALROM -DF3DEX_GBI -DWIN32 "
        "-DSSSV -DVERSION_US -DNON_MATCHING -DAVOID_UB)\n"
        "inc=(-I\"$compat\" -I\"$work\" -I\"$stage/include\" "
        "-idirafter \"$stage/include/2.0I\" -I\"$stage/include/2.0I/PR\")\n"
        "gcc \"${cflags[@]}\" \"${defs[@]}\" \"${inc[@]}\" "
        "-include \"$compat/PR/ultratypes.h\" "
        "-c \"$src/gu_compat.c\" -o gu_compat.obj\n"
        "gcc \"${cflags[@]}\" \"${defs[@]}\" \"${inc[@]}\" "
        "-include \"$compat/PR/ultratypes.h\" "
        "-c \"$tests/starfield_host_test.c\" -o test.obj\n"
        "gcc -fsanitize=address,undefined -fno-omit-frame-pointer "
        "gu_compat.obj test.obj -lm -o starfield_host_test\n"
        "ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 "
        "./starfield_host_test\n",
        encoding="utf-8", newline="\n")
    run = subprocess.run(["wsl", "-e", "bash", wsl_path(build_sh)],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, encoding="utf-8", errors="replace",
                         timeout=300)
    print(run.stdout, end="")
    return run.returncode


if __name__ == "__main__":
    raise SystemExit(main())
