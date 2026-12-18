#!/usr/bin/env python3
"""Build and run the original audiomgr+csplayer integration host regression.

Stages the pinned game tree with --native-audio, compiles the staged
audiomgr.c and pinned csplayer.c against the native AL runtime with host OS/DMA
doubles, and drives original game events (title music, SFX) through the
32000 Hz AI/sink path. Reads the local owner-provided ROM only if present; no
ROM bytes are committed or printed. Local WAV evidence is written under
out/native/evidence/session54/audio/ when the ROM is available.
"""
from __future__ import annotations

import shlex
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = "1ed404c386dba09450502b96b631643e343b09e3"
ROOT = REPO / "out" / "native" / "tests" / "audio_game_host"
EVIDENCE_AUDIO = REPO / "out" / "native" / "evidence" / "session54" / "audio"
ROM_PATH = REPO / "rom" / "SpaceStation Silicon Valley (USA).z64"

HOST_DEFSYMS = [
    ("_alBankFile1SegmentRomStart", "0x12EDC0"),
    ("_alBankFile1SegmentRomEnd", "0x133450"),
    ("_alTable1SegmentRomStart", "0x133450"),
    ("_alTable1SegmentRomEnd", "0x1B6510"),
    ("_alBankFile2SegmentRomStart", "0x1B6510"),
    ("_alBankFile2SegmentRomEnd", "0x1C7C80"),
    ("_alTable2SegmentRomStart", "0x1C7C80"),
    ("_alTable2SegmentRomEnd", "0x40B210"),
    ("_alSeqFileSegmentRomStart", "0x40B210"),
    ("_alSeqFileSegmentRomEnd", "0x42DCA0"),
]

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
        TESTS / "audio_game_host_test.c",
    ]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    stage = ROOT / "stage"
    proc = subprocess.run(
        [sys.executable, str(TOOLS / "stage_game_sources.py"),
         "--sssv", str(PIN), "--stage", str(stage), "--pin", PIN_COMMIT,
         "--repo", str(REPO), "--overlay2-linked", "--native-audio"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
    if proc.returncode != 0:
        print(proc.stdout)
        return proc.returncode

    audiomgr = stage / "src.us" / "core" / "audiomgr.c"
    csplayer = PIN / "src.us" / "libultra" / "audio" / "csplayer.c"
    exe = ROOT / "audio_game_host_test"

    common_flags = [
        "-std=c17", "-O1", "-g", "-fno-strict-aliasing", "-fwrapv",
        "-fsigned-char", "-fno-omit-frame-pointer", "-pthread",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
        "-D_LANGUAGE_C", "-D_FINALROM", "-DF3DEX_GBI", "-DSSSV",
        "-DVERSION_US", "-DNON_MATCHING", "-DAVOID_UB", "-DNDEBUG",
    ]
    includes = [
        "-I", wsl_path(COMPAT),
        "-I", wsl_path(SRC),
        "-I", wsl_path(stage / "include"),
        "-I", wsl_path(PIN / "src.us"),
        "-I", wsl_path(PIN / "src.us" / "core"),
        "-I", wsl_path(PIN / "src.us" / "libultra" / "audio"),
        "-idirafter", wsl_path(stage / "include" / "2.0I" / "PR"),
        "-idirafter", wsl_path(stage / "include" / "2.0I"),
    ]
    # The runtime/test objects are built strict; the pinned game sources use
    # IDO idioms and are compiled with warnings suppressed but same sanitizers.
    cmd = ["set -e"]
    objects = []
    for name in RUNTIME_SOURCES:
        obj = ROOT / (name + ".o")
        objects.append(obj)
        cmd.append("gcc " + " ".join(
            shlex.quote(x) for x in
            ["-std=c17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
             "-fno-omit-frame-pointer", "-pthread",
             "-fsanitize=address,undefined",
             "-fno-sanitize-recover=undefined",
             "-D_LANGUAGE_C", "-D_FINALROM", "-DF3DEX_GBI", "-DSSSV",
             "-DVERSION_US", "-DNON_MATCHING", "-DAVOID_UB", "-DNDEBUG",
             "-DSSSV_AL_DEBUG"]
            + includes + ["-c", wsl_path(SRC / name), "-o", wsl_path(obj)]))
    game_objects = []
    for src, label in ((audiomgr, "audiomgr"), (csplayer, "csplayer")):
        obj = ROOT / (label + ".o")
        game_objects.append(obj)
        cmd.append("gcc " + " ".join(
            shlex.quote(x) for x in
            ["-std=c17", "-O1", "-g", "-w", "-fno-omit-frame-pointer",
             "-pthread", "-fsanitize=address,undefined",
             "-fno-sanitize-recover=undefined"]
            + common_flags + includes +
            ["-c", wsl_path(src), "-o", wsl_path(obj)]))
    test_obj = ROOT / "audio_game_host_test.o"
    objects.append(test_obj)
    cmd.append("gcc " + " ".join(
        shlex.quote(x) for x in
        ["-std=c17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
         "-fno-omit-frame-pointer", "-pthread",
         "-fsanitize=address,undefined",
         "-fno-sanitize-recover=undefined",
         "-D_LANGUAGE_C", "-D_FINALROM", "-DF3DEX_GBI", "-DSSSV",
         "-DVERSION_US", "-DNON_MATCHING", "-DAVOID_UB", "-DNDEBUG"]
        + includes +
        ["-c", wsl_path(TESTS / "audio_game_host_test.c"), "-o", wsl_path(test_obj)]))
    defsyms = ["-Wl,--defsym=%s=%s" % (n, v) for n, v in HOST_DEFSYMS]
    link = (
        ["gcc", "-no-pie", "-fsanitize=address,undefined",
         "-fno-sanitize-recover=undefined", "-pthread"]
        + [wsl_path(o) for o in objects + game_objects]
        + defsyms + ["-o", wsl_path(exe), "-lm"]
    )
    cmd.append(" ".join(shlex.quote(x) for x in link))
    title_wav = EVIDENCE_AUDIO / "title_music_host.wav"
    sfx_wav = EVIDENCE_AUDIO / "sfx_143_host.wav"
    if ROM_PATH.is_file():
        EVIDENCE_AUDIO.mkdir(parents=True, exist_ok=True)
        run = [wsl_path(exe), wsl_path(ROM_PATH), wsl_path(title_wav),
               wsl_path(sfx_wav)]
    else:
        run = [wsl_path(exe), "/nonexistent/rom.z64"]
    cmd.append("timeout 30s " + " ".join(shlex.quote(x) for x in run))
    script = "\n".join(cmd)
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", script],
                              capture_output=True, text=True, timeout=120)
    except subprocess.TimeoutExpired as exc:
        for stream in (exc.stdout, exc.stderr):
            if stream:
                text = stream.decode(errors="replace") if isinstance(stream, bytes) else stream
                print(text)
        print("TIMEOUT: audio_game_host_test exceeded 120s")
        return 124
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    return proc.returncode


if __name__ == "__main__":
    raise SystemExit(main())
