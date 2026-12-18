#!/usr/bin/env python3
"""Build and run the Session 55 original SFX bank coverage host test (WSL GCC ASan/UBSan).

Uses the production bank parser and VADPCM decoder against the local owner ROM
(returns 77 without a ROM). Writes a local-only JSON report and raw decoded
WAV evidence under out/native/evidence/session55/ (gitignored).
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
ROOT = REPO / "out" / "native" / "tests" / "audio_sfx_coverage"
ROM_PATH = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"
EVIDENCE = REPO / "out" / "native" / "evidence" / "session55"
REPORT = EVIDENCE / "sfx-bank-coverage.json"
RAW_WAV_DIR = EVIDENCE / "audio" / "raw"

RUNTIME_SOURCES = [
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
    required = [SRC / name for name in RUNTIME_SOURCES] + [
        COMPAT / "sssvnx_audio_hooks.h",
        TESTS / "audio_sfx_coverage_host_test.c",
    ]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    ROOT.mkdir(parents=True, exist_ok=True)
    if ROM_PATH.is_file():
        RAW_WAV_DIR.mkdir(parents=True, exist_ok=True)
    exe = ROOT / "audio_sfx_coverage_host_test"
    includes = [
        COMPAT,
        SRC,
        PIN / "src.us" / "libultra" / "audio",
        PIN / "src.us" / "core",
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
    for name in RUNTIME_SOURCES:
        cmd_parts.append(wsl_path(SRC / name))
    cmd_parts.append(wsl_path(TESTS / "audio_sfx_coverage_host_test.c"))
    cmd_parts += ["-o", wsl_path(exe), "-lm"]
    build_cmd = " ".join(shlex.quote(x) for x in cmd_parts)
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", build_cmd],
                              capture_output=True, text=True, timeout=180)
    except subprocess.TimeoutExpired:
        print("TIMEOUT: audio_sfx_coverage compile exceeded 180s")
        return 124
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    if proc.returncode != 0:
        return proc.returncode
    if ROM_PATH.is_file():
        run = [wsl_path(exe), wsl_path(ROM_PATH), wsl_path(REPORT),
               wsl_path(RAW_WAV_DIR)]
    else:
        run = [wsl_path(exe), "/nonexistent/rom.z64"]
    run_cmd = "timeout 120s " + " ".join(shlex.quote(x) for x in run)
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", run_cmd],
                              capture_output=True, text=True, timeout=180)
    except subprocess.TimeoutExpired:
        print("TIMEOUT: audio_sfx_coverage run exceeded 180s")
        return 124
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
