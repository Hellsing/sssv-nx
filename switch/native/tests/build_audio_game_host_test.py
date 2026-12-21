#!/usr/bin/env python3
"""Build and run the original audiomgr+native ALCSPlayer integration host regression.

Stages the pinned game tree with --native-audio, compiles the staged
audiomgr.c and the project-owned native ALCSPlayer (audio_al_csplayer.c) +
music bridge against the native AL runtime with host OS/DMA doubles, and
drives original game events (title music, individual SFX, newscaster subtitle
timeline with/without music) through the 32000 Hz AI/sink path. No proprietary
csplayer.c is compiled. Reads the local owner-provided ROM only if present;
no ROM bytes are committed or printed. Local WAV evidence is written under
out/native/evidence/session55/audio/ when the ROM is available.
"""
from __future__ import annotations

import array
import re
import shlex
import shutil
import subprocess
import sys
import wave
from pathlib import Path

from pin_reader import sssv_pin

REPO = Path(__file__).resolve().parents[3]
SRC = REPO / "switch" / "native" / "src"
COMPAT = REPO / "switch" / "native" / "compat"
TESTS = REPO / "switch" / "native" / "tests"
TOOLS = REPO / "switch" / "native" / "tools"
PIN = REPO.parent / "sssv-native" / "sssv"
PIN_COMMIT = sssv_pin(REPO)
ROOT = REPO / "out" / "native" / "tests" / "audio_game_host"
EVIDENCE_AUDIO = REPO / "out" / "native" / "evidence" / "session55" / "audio"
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
    "audio_al_seq_common.c",
    "audio_al_player.c",
    "audio_al_csplayer.c",
    "audio_al_music_bridge.c",
    "audio_al_synth.c",
    "audio_mixer.c",
    "audio_ai.c",
]


def wsl_path(path: Path) -> str:
    text = str(path.resolve())
    if len(text) < 3 or text[1] != ":":
        return text.replace("\\", "/")
    return "/mnt/" + text[0].lower() + text[2:].replace("\\", "/")


def parse_newscaster_timeline(
        overlay_path: Path,
) -> tuple[list[tuple[int, int, int, float]], int, int]:
    """Parse the original subtitle tables and simulate gIntroSceneState case 2.

    Returns (events, final_frame, reward_frame) where each event is (frame,
    sound_id, volume, pitch_multiplier). Mirrors the original control flow
    including the state 9 interruption at D_80299FF0 == 17 (which skips table
    index 17), the D_80299E18 terminator reset, and the 0xFF sound sentinel.
    """
    src = overlay_path.read_text(encoding="utf-8", errors="replace")
    tables: dict[str, list[tuple[int, int, int]]] = {}
    for m in re.finditer(
            r"SubtitleText\s+(\w+)\s*\[(\d+)\]\s*=\s*\{(.*?)\};", src, re.S):
        name, declared, body = m.group(1), int(m.group(2)), m.group(3)
        entries = [
            tuple(int(x, 0) for x in em.groups())
            for em in re.finditer(
                r"\{\s*(0x[0-9A-Fa-f]+|\d+)\s*,\s*(0x[0-9A-Fa-f]+|\d+)"
                r"\s*,\s*(0x[0-9A-Fa-f]+|\d+)\s*,?\s*\}", body)
        ]
        if len(entries) != declared:
            raise RuntimeError(
                f"subtitle table {name}: parsed {len(entries)} entries, "
                f"declared {declared}")
        tables[name] = entries
    m = re.search(
        r"Subtitle\s+D_80299960_63D000\s*\[28\]\s*=\s*\{(.*?)\};", src, re.S)
    if not m:
        raise RuntimeError("newscaster subtitle table declaration not found")
    subs = [
        (em.group(1), int(em.group(2), 0))
        for em in re.finditer(
            r"\{\s*(\w+)\s*,\s*(0x[0-9A-Fa-f]+|\d+)\s*,"
            r"\s*(0x[0-9A-Fa-f]+|\d+)\s*\}", m.group(1))
    ]
    if len(subs) != 28:
        raise RuntimeError(f"expected 28 subtitle references, got {len(subs)}")
    static_high = 0
    for name, _sid in subs:
        if name not in tables:
            raise RuntimeError(f"missing subtitle table {name}")
        for _st, _pad, sfx in tables[name]:
            if 288 <= sfx <= 298:
                static_high += 1
    if static_high != 37:
        raise RuntimeError(f"expected 37 static high-ID refs, got {static_high}")

    events: list[tuple[int, int, int, float]] = []
    frame = 0
    tick = 0
    idx = 0
    entry = 0
    state9_tick = 0
    in_state9 = False
    reward_frame = -1
    while frame < 6000:
        frame += 1
        if in_state9:
            if state9_tick == 300:
                in_state9 = False
            state9_tick += 1
            continue
        tick = (tick + 1) & 0xFFFF
        if entry != 0xFF:
            msg = tables[subs[entry][0]]
            if tick == msg[idx][0]:
                sfx = msg[idx][2]
                if sfx != 0xFF:
                    vol = 0x2500 if sfx == 0x57 else 0x5500
                    events.append((frame, sfx, vol, 1.2))
                idx = (idx + 1) & 0xFF
            else:
                if msg[idx][0] == 0 and entry < 28:
                    idx = 0
                    tick = 0
                    entry = (entry + 1) & 0xFF
        if entry == 17:
            entry = 18
            in_state9 = True
            state9_tick = 0
        if entry == 0x1C:
            entry = 0xFF
            reward_frame = frame
        if entry == 0xFF and tick > 45:
            break
    if len(events) != 55:
        raise RuntimeError(f"expected 55 newscaster runtime events, got {len(events)}")
    high_events = sum(1 for _f, sid, _v, _p in events if 288 <= sid <= 298)
    if high_events != 37:
        raise RuntimeError(f"expected 37 runtime high-ID events, got {high_events}")
    if any(sid == 0x57 and vol != 0x2500 for _f, sid, vol, _p in events):
        raise RuntimeError("0x57 volume mismatch")
    if any(sid != 0x57 and vol != 0x5500 for _f, sid, vol, _p in events):
        raise RuntimeError("high-ID volume mismatch")
    if reward_frame != 2534:
        raise RuntimeError(f"expected reward sound frame 2534, got {reward_frame}")
    return events, frame, reward_frame


def write_events_header(path: Path, events: list[tuple[int, int, int, float]],
                        final_frame: int, reward_frame: int) -> None:
    lines = [
        "/* Generated from the pinned original overlay1_6384F0.c subtitle tables",
        "   and gIntroSceneState case 2 control flow (local test artifact). */",
        "#pragma once",
        f"#define NEWSCASTER_FINAL_FRAME {final_frame}",
        f"#define NEWSCASTER_REWARD_FRAME {reward_frame}",
        f"#define NEWSCASTER_EVENT_COUNT {len(events)}",
        "typedef struct { int frame; int id; int volume; float pitch; } NewscasterEvent;",
        "static const NewscasterEvent kNewscasterEvents[NEWSCASTER_EVENT_COUNT] = {",
    ]
    for frame, sid, vol, pitch in events:
        lines.append(f"    {{ {frame}, {sid}, 0x{vol:X}, {pitch:.1f}f }},")
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    required = [SRC / name for name in RUNTIME_SOURCES] + [
        COMPAT / "sssvnx_al_audio.h",
        COMPAT / "PR" / "ultratypes.h",
        COMPAT / "sssvnx_audio_hooks.h",
        TESTS / "audio_game_host_test.c",
    ]
    missing = [str(p) for p in required if not p.is_file()]
    if missing:
        print("RESTORE_ERROR missing required files: " + ", ".join(missing))
        return 2
    overlay = PIN / "src.us" / "overlay1_6384F0.c"
    if not overlay.is_file():
        print("RESTORE_ERROR missing pinned overlay1_6384F0.c")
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
    try:
        events, final_frame, reward_frame = parse_newscaster_timeline(overlay)
    except Exception as exc:  # noqa: BLE001 - fail closed with diagnostics
        print(f"RESTORE_ERROR newscaster timeline: {exc}")
        return 2
    if ROOT.exists():
        shutil.rmtree(ROOT)
    ROOT.mkdir(parents=True)
    write_events_header(ROOT / "newscaster_events.h", events, final_frame,
                        reward_frame)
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
        "-I", wsl_path(ROOT),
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
    for src, label in ((audiomgr, "audiomgr"),):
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
    script = "\n".join(cmd)
    try:
        proc = subprocess.run(["wsl", "bash", "-lc", script],
                              capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired:
        print("TIMEOUT: audio_game_host_test compile exceeded 300s")
        return 124
    if proc.stdout:
        print(proc.stdout, end="")
    if proc.stderr:
        print(proc.stderr, end="", file=sys.stderr)
    if proc.returncode != 0:
        return proc.returncode

    if not ROM_PATH.is_file():
        run_args = [wsl_path(exe), "/nonexistent/rom.z64"]
        try:
            run = subprocess.run(
                ["wsl", "bash", "-lc",
                 "timeout 120s " + " ".join(shlex.quote(x) for x in run_args)],
                capture_output=True, text=True, timeout=180)
        except subprocess.TimeoutExpired:
            print("TIMEOUT: audio_game_host_test missing-rom mode exceeded 180s")
            return 124
        if run.stdout:
            print(run.stdout, end="")
        if run.stderr:
            print(run.stderr, end="", file=sys.stderr)
        return run.returncode

    EVIDENCE_AUDIO.mkdir(parents=True, exist_ok=True)
    news_names = ("newscaster_sfx_only.wav", "newscaster_music_only.wav",
                  "newscaster_combined.wav")
    for name in news_names:
        (EVIDENCE_AUDIO / name).unlink(missing_ok=True)
    rc = 0
    for mode in ["base", "news_sfx", "news_music", "news_combined"]:
        run_args = [wsl_path(exe), wsl_path(ROM_PATH),
                    wsl_path(EVIDENCE_AUDIO), mode]
        try:
            run = subprocess.run(
                ["wsl", "bash", "-lc",
                 "timeout 240s " + " ".join(shlex.quote(x) for x in run_args)],
                capture_output=True, text=True, timeout=300)
        except subprocess.TimeoutExpired:
            print(f"TIMEOUT: audio_game_host_test mode={mode} exceeded 300s")
            return 124
        if run.stdout:
            print(run.stdout, end="")
        if run.stderr:
            print(run.stderr, end="", file=sys.stderr)
        if run.returncode != 0:
            rc = run.returncode
    if rc != 0:
        print("HOST_NEWS_MIX NOT RUN: host mode failed")
        return rc
    missing = [name for name in news_names
               if not (EVIDENCE_AUDIO / name).is_file()]
    if missing:
        print("HOST_NEWS_MIX FAIL missing_wav " + ",".join(missing))
        return 1

    # Verify the production mixing sum across the three fresh-process runs.
    # The C test asserts each isolated run has clipped_samples == 0, so the
    # clipped s16 WAVs are valid operands for clip(sfx + music) == combined.
    arrays = []
    for name in news_names:
        path = EVIDENCE_AUDIO / name
        try:
            with wave.open(str(path), "rb") as wav:
                if (wav.getnchannels() != 2 or wav.getsampwidth() != 2 or
                        wav.getframerate() != 32000 or wav.getcomptype() != "NONE"):
                    print(f"HOST_NEWS_MIX FAIL bad_wav_format {name}")
                    return 1
                frames = wav.getnframes()
                raw = wav.readframes(frames)
        except (OSError, wave.Error) as exc:
            print(f"HOST_NEWS_MIX FAIL bad_wav {name}: {exc}")
            return 1
        if frames <= 0 or len(raw) != frames * 4:
            print(f"HOST_NEWS_MIX FAIL bad_wav_size {name}")
            return 1
        arr = array.array("h")
        arr.frombytes(raw)
        if sys.byteorder != "little":
            arr.byteswap()
        arrays.append(arr)
    if not (len(arrays[0]) == len(arrays[1]) == len(arrays[2])):
        print(f"HOST_NEWS_MIX FAIL length_mismatch "
              f"{len(arrays[0])} {len(arrays[1])} {len(arrays[2])}")
        return 1
    mismatches = 0
    for i in range(len(arrays[0])):
        total = arrays[0][i] + arrays[1][i]
        if total > 32767:
            total = 32767
        elif total < -32768:
            total = -32768
        if arrays[2][i] != total:
            mismatches += 1
    print(f"HOST_NEWS_MIX compare_samples={len(arrays[0])} "
          f"mismatches={mismatches}")
    print("HOST_NEWS_MIX RESULT:", "PASS" if mismatches == 0 else "FAIL")
    return 0 if mismatches == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
