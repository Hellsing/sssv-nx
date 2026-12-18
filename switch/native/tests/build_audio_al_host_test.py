#!/usr/bin/env python3
"""Build and run the SSSV native AL runtime host regression (WSL GCC ASan/UBSan).

Compiles the original audio runtime sources against the pinned out-of-tree
2.0I headers (fixed-width PR/ultratypes.h from compat/) and synthetic fixtures.
No ROM data is used.
"""
from __future__ import annotations

import shlex
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
PIN = REPO.parent / "sssv-native" / "sssv"
ROOT = REPO / "out" / "native" / "tests" / "audio_al_host"

AUDIO_SOURCES = [
    "audio_al_core.c",
    "audio_al_bank.c",
    "audio_al_cseq.c",
    "audio_al_player.c",
    "audio_al_synth.c",
    "audio_mixer.c",
    "audio_ai.c",
]


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def main() -> int:
    required = [SRC / name for name in AUDIO_SOURCES] + [
        COMPAT / "sssvnx_audio_hooks.h",
        SRC / "audio_mixer.h",
        TESTS / "audio_al_host_test.c",
    ]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    ROOT.mkdir(parents=True, exist_ok=True)
    exe = ROOT / "audio_al_host_test"
    includes = [
        COMPAT,
        SRC,
        PIN / "src.us" / "libultra" / "audio",
    ]
    cmd_parts = [
        "gcc", "-std=c17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
        "-pthread", "-fsanitize=address,undefined",
        "-fno-sanitize-recover=undefined", "-fno-omit-frame-pointer",
        "-D_LANGUAGE_C", "-D_FINALROM", "-DF3DEX_GBI", "-DSSSV",
        "-DVERSION_US", "-DNON_MATCHING", "-DAVOID_UB", "-DNDEBUG",
    ]
    for inc in includes:
        cmd_parts += ["-I", wsl_path(inc)]
    cmd_parts += ["-idirafter", wsl_path(PIN / "include" / "2.0I")]
    cmd_parts += ["-idirafter", wsl_path(PIN / "include")]
    for name in AUDIO_SOURCES:
        cmd_parts.append(wsl_path(SRC / name))
    cmd_parts.append(wsl_path(TESTS / "audio_al_host_test.c"))
    cmd_parts += ["-o", wsl_path(exe), "-lm"]
    run_cmd = " && ".join([
        " ".join(shlex.quote(x) for x in cmd_parts),
        shlex.quote(wsl_path(exe)),
    ])
    proc = subprocess.run(["wsl", "bash", "-lc", run_cmd],
                          capture_output=True, text=True)
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
