#!/usr/bin/env python3
"""Compile and run the AL header ABI comparison host regression.

Builds the same comparison source twice: against the pinned game SDK public
2.0I headers (with the project-owned PR/ultratypes.h width override) and
against switch/native/compat/sssvnx_al_audio.h. Every recorded size, offset and
constant must match. Synthetic host toolchain check; no game/proprietary audio
source or ROM data is compiled.
"""
from __future__ import annotations

import shlex
import subprocess
import sys
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
ROOT = REPO / "out" / "native" / "tests" / "audio_al_abi_compare"


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    required = [
        COMPAT / "sssvnx_al_audio.h",
        COMPAT / "PR" / "ultratypes.h",
        PIN / "include" / "2.0I" / "PR" / "libaudio.h",
        TESTS / "audio_al_abi_compare_host_test.c",
    ]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    pin_head = subprocess.run(
        ["git", "-C", str(PIN), "rev-parse", "HEAD"],
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    pin_diff = subprocess.run(
        ["git", "-C", str(PIN), "diff", "--ignore-cr-at-eol", "--quiet", "HEAD"])
    if pin_head.returncode != 0 or pin_head.stdout.strip() != PIN_COMMIT:
        print(f"RESTORE_ERROR pinned checkout mismatch: "
              f"{pin_head.stdout.strip()} != {PIN_COMMIT}")
        return 2
    if pin_diff.returncode != 0:
        print("RESTORE_ERROR pinned checkout has tracked modifications")
        return 2
    ROOT.mkdir(parents=True, exist_ok=True)
    src = TESTS / "audio_al_abi_compare_host_test.c"
    pinned_obj = ROOT / "pinned.o"
    compat_obj = ROOT / "compat.o"
    main_obj = ROOT / "main.o"
    exe = ROOT / "audio_al_abi_compare_host_test"
    base_flags = [
        "gcc", "-std=c17", "-O1", "-g", "-c",
        "-D_LANGUAGE_C", "-D_FINALROM", "-DF3DEX_GBI", "-DSSSV",
        "-DVERSION_US", "-DNON_MATCHING", "-DAVOID_UB", "-DNDEBUG",
    ]
    # Pinned public SDK header translation unit (game-side layout reference).
    pinned_cmd = (
        base_flags + ["-w", "-DSSSV_ABI_PINNED=1"]
        + ["-I", wsl_path(COMPAT)]
        + ["-I", wsl_path(PIN / "include" / "2.0I")]
        + ["-I", wsl_path(PIN / "include" / "2.0I" / "PR")]
        + ["-I", wsl_path(PIN / "include")]
        + [wsl_path(src), "-o", wsl_path(pinned_obj)]
    )
    compat_cmd = (
        base_flags + ["-Wall", "-Wextra", "-Werror"]
        + ["-I", wsl_path(COMPAT)]
        + [wsl_path(src), "-o", wsl_path(compat_obj)]
    )
    main_cmd = (
        base_flags + ["-Wall", "-Wextra", "-Werror", "-DSSSV_ABI_MAIN=1"]
        + [wsl_path(src), "-o", wsl_path(main_obj)]
    )
    link_cmd = [
        "gcc", "-no-pie",
        wsl_path(pinned_obj), wsl_path(compat_obj), wsl_path(main_obj),
        "-o", wsl_path(exe),
    ]
    script = "\n".join([
        "set -e",
        " ".join(shlex.quote(x) for x in pinned_cmd),
        " ".join(shlex.quote(x) for x in compat_cmd),
        " ".join(shlex.quote(x) for x in main_cmd),
        " ".join(shlex.quote(x) for x in link_cmd),
        shlex.quote(wsl_path(exe)),
    ])
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", script],
                              capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired:
        print("TIMEOUT: audio_al_abi_compare_host_test exceeded 300s")
        return 124
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
