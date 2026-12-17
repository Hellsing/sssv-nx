#!/usr/bin/env python3
"""Original host-only N07 audio contract probe for SSSV-NX (session 43).

This read-only tool executes no game, ROM or SDK audio code. It inspects the
pinned local checkouts and the production boundary to record:

  * the fail-closed audio-disabled contract (staged ``initialise_audio`` skip,
    ``gAudioInitialized == 0`` guards, exact AL stub boundary);
  * the existing libultraship PCM bridge (``AudioPlayerPlayFrame`` ->
    ``AudioPlayer::Play`` -> SDK ``SDLAudioPlayer``) and the sample-rate gap
    between the game's 32000 Hz AI output and the SDK 44100 Hz default;
  * the missing CPU-side AL/RSP executor evidence: SGI proprietary 2.0I
    headers, the tracked MIPS big-endian ``libultra_rom.a`` archive members,
    and the ROM-resident ``aspMain`` microcode segments;
  * the four distinct audio stages (backend initialized, PCM generated, PCM
    submitted, audible) so a later N07 increment cannot silently claim more
    than it proves.

Exit status is 0 only when every expected boundary fact holds. It never
enables audio, writes pins, or accesses the console.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

REPO_DEFAULT = Path(__file__).resolve().parents[2]
SSSV_PIN_DEFAULT = REPO_DEFAULT.parent / "sssv-native" / "sssv"
LUS_PIN_DEFAULT = REPO_DEFAULT.parent / "sssv-native" / "libultraship-nx-fork"

AUDIO_SYMBOL_ALIASES = {"alHeapAlloc": "alHeapDBAlloc"}
REQUIRED_SYNTH_FATAL_STUBS = (
    "alInit",
    "alHeapDBAlloc",
    "alBnkfNew",
    "alSeqFileNew",
    "alCSeqNew",
    "alAudioFrame",
)
AUDIO_MEMBER_RE = re.compile(
    r"^(?:syn(?!cputchars).*|seq.*|cseq.*|csp.*|sndp.*|bnkf\.o|"
    r"heap(?:check|init|malloc)\.o|copy\.o|filter\.o|reverb\.o|"
    r"resample\.o|env\.o|cents2ratio\.o|aisetnextbuf\.o|asp.*)$",
    re.IGNORECASE,
)
REUSE_RESEARCH = [
    {
        "name": "libultraship-nx AudioPlayerPlayFrame",
        "finding": "Existing PCM submission bridge (interleaved S16 stereo) "
                   "is present in SDK source; unused by the game route and "
                   "discarded from the current production link.",
    },
    {
        "name": "libreultra (local research @ 1aca5c13)",
        "finding": "2.0I headers and AL source mirror; no LICENSE file and "
                   "carries SGI proprietary notices; command generation only "
                   "(no CPU mixer/RSP aspMain executor).",
    },
    {
        "name": "ultralib (local research @ e24c8367)",
        "finding": "2.0I AL source mirror; no LICENSE file and carries SGI "
                   "proprietary notices; command generation only (no CPU "
                   "mixer/RSP aspMain executor).",
    },
    {
        "name": "mupen64plus-rsp-hle",
        "finding": "GPL-2.0-only; incompatible with the GPL-3.0 SSSV-NX "
                   "runtime (same policy that excludes GLideN64).",
    },
    {
        "name": "N64ModernRuntime",
        "finding": "GPL-3.0 with ROM-derived aspMain microcode data; not "
                   "acceptable as original reusable source.",
    },
    {
        "name": "Shipwright-NX",
        "finding": "No root license; not a source for an AL/RSP executor.",
    },
    {
        "name": "2Ship2Harkinian decomp audio mixer",
        "finding": "CC0 reference noted by research; not integrated, still "
                   "requires an original Acmd executor and PCM rate contract.",
    },
]


def strip_c_comments(text: str) -> str:
    """Remove C block and line comments while preserving newlines."""
    out: list[str] = []
    i = 0
    n = len(text)
    state = "code"
    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == "code":
            if ch == "/" and nxt == "*":
                state = "block"
                out.append("  ")
                i += 2
                continue
            if ch == "/" and nxt == "/":
                state = "line"
                out.append("  ")
                i += 2
                continue
            if ch == '"':
                state = "string"
            elif ch == "'":
                state = "char"
            out.append(ch)
            i += 1
        elif state == "block":
            if ch == "*" and nxt == "/":
                state = "code"
                out.append("  ")
                i += 2
            else:
                out.append("\n" if ch == "\n" else " ")
                i += 1
        elif state == "line":
            if ch == "\n":
                state = "code"
                out.append("\n")
            else:
                out.append(" ")
            i += 1
        elif state == "string":
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == '"':
                state = "code"
            i += 1
        else:  # char
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == "'":
                state = "code"
            i += 1
    return "".join(out)


def extract_audio_symbols(text: str) -> list[str]:
    """Return sorted al[A-Z] names called or declared in uncommented C."""
    clean = strip_c_comments(text)
    return sorted(set(re.findall(r"\b(al[A-Z][A-Za-z0-9_]*)\s*\(", clean)))


def extract_definitions(text: str) -> list[str]:
    """Return sorted al[A-Z] function definitions (name followed by body)."""
    clean = strip_c_comments(text)
    pattern = re.compile(
        r"(?m)^[A-Za-z_][A-Za-z0-9_\s\*]*?\b(al[A-Z][A-Za-z0-9_]*)\s*"
        r"\([^;{}]*\)\s*\{")
    return sorted(set(pattern.findall(clean)))


def _function_bodies(clean: str, name_pattern: str) -> list[str]:
    bodies: list[str] = []
    for match in re.finditer(
            r"\b" + name_pattern + r"\s*\([^)]*\)\s*\{", clean):
        start = clean.find("{", match.start())
        if start < 0:
            continue
        depth = 0
        end = len(clean)
        for index in range(start, len(clean)):
            if clean[index] == "{":
                depth += 1
            elif clean[index] == "}":
                depth -= 1
                if depth == 0:
                    end = index + 1
                    break
        bodies.append(clean[start:end])
    return bodies


def _calls_in_unused_functions(text: str) -> tuple[set[str], set[str]]:
    """Return (calls inside unused_func_* bodies, remaining live calls)."""
    clean = strip_c_comments(text)
    unused_regions: list[tuple[int, int]] = []
    for match in re.finditer(r"\bunused_func_\w+\s*\([^)]*\)\s*\{", clean):
        start = clean.find("{", match.start())
        if start < 0:
            continue
        depth = 0
        end = len(clean)
        for index in range(start, len(clean)):
            if clean[index] == "{":
                depth += 1
            elif clean[index] == "}":
                depth -= 1
                if depth == 0:
                    end = index + 1
                    break
        unused_regions.append((start, end))
    dead_calls: set[str] = set()
    for start, end in unused_regions:
        dead_calls.update(
            re.findall(r"\b(al[A-Z][A-Za-z0-9_]*)\s*\(", clean[start:end]))
    live_parts: list[str] = []
    cursor = 0
    for start, end in sorted(unused_regions):
        live_parts.append(clean[cursor:start])
        cursor = max(cursor, end)
    live_parts.append(clean[cursor:])
    live_calls = set(
        re.findall(r"\b(al[A-Z][A-Za-z0-9_]*)\s*\(", "\n".join(live_parts)))
    return dead_calls - live_calls, live_calls


def analyze_symbol_boundary(game_sources: dict[str, str],
                            stubs_text: str) -> dict:
    """Compare live AL calls in game audio sources with provided symbols."""
    all_calls: set[str] = set()
    game_defined: set[str] = set()
    live_calls: set[str] = set()
    dead_only: set[str] = set()
    for relative, text in sorted(game_sources.items()):
        all_calls.update(extract_audio_symbols(text))
        game_defined.update(extract_definitions(text))
        dead, live = _calls_in_unused_functions(text)
        dead_only.update(dead)
        live_calls.update(live)
    stub_defined = set(extract_definitions(stubs_text))
    provided = set(game_defined) | set(stub_defined)
    for alias, target in AUDIO_SYMBOL_ALIASES.items():
        if target in provided:
            provided.add(alias)
    missing = sorted(live_calls - provided)
    return {
        "ok": not missing,
        "calls": sorted(all_calls),
        "live_calls": sorted(live_calls),
        "game_defined": sorted(game_defined),
        "stub_defined": sorted(stub_defined),
        "aliases": dict(AUDIO_SYMBOL_ALIASES),
        "dead_source_only": sorted(dead_only),
        "missing": missing,
    }


def scan_proprietary_header(text: str) -> bool:
    upper = text.upper()
    return ("UNPUBLISHED PROPRIETARY" in upper and
            "SILICON GRAPHICS" in upper)


def is_mips_be32_elf(data: bytes) -> bool:
    if len(data) < 20 or data[:4] != b"\x7fELF":
        return False
    ei_class = data[4]
    ei_data = data[5]
    e_machine = int.from_bytes(data[18:20], "big")
    return ei_class == 1 and ei_data == 2 and e_machine == 8


def parse_ar_archive(data: bytes) -> list[tuple[str, bytes]]:
    if not data.startswith(b"!<arch>\n"):
        return []
    members: list[tuple[str, bytes]] = []
    pos = 8
    while pos + 60 <= len(data):
        header = data[pos:pos + 60]
        pos += 60
        raw_name = header[:16].decode("ascii", "replace").strip()
        raw_size = header[48:58].decode("ascii", "replace").strip()
        try:
            size = int(raw_size)
        except ValueError:
            break
        body = data[pos:pos + size]
        pos += size + (size & 1)
        name = raw_name.rstrip("/")
        if name.startswith("#1/"):
            long_len = int(name[3:] or "0")
            name = body[:long_len].decode("ascii", "replace").rstrip("\x00")
            body = body[long_len:]
        members.append((name, body))
    return members


def analyze_archive(path: Path) -> dict:
    if not path.is_file():
        return {"ok": False, "error": "archive missing",
                "audio_member_count": 0,
                "all_audio_members_mips_be32": False}
    data = path.read_bytes()
    members = parse_ar_archive(data)
    audio_members = [name for name, _body in members
                     if AUDIO_MEMBER_RE.match(name)]
    bad: list[str] = []
    for name, body in members:
        if name in audio_members and not is_mips_be32_elf(body):
            bad.append(name)
    return {
        "ok": bool(audio_members) and not bad,
        "path": str(path),
        "sha256": hashlib.sha256(data).hexdigest().upper(),
        "bytes": len(data),
        "members_total": len(members),
        "audio_members": sorted(set(audio_members)),
        "audio_member_count": len(set(audio_members)),
        "all_audio_members_mips_be32": bool(audio_members) and not bad,
        "non_mips_audio_members": sorted(bad),
    }


def analyze_pcm_contract(*, game_text: str, bridge_header: str,
                         bridge_source: str, player_cpp: str,
                         player_h: str, sdl_cpp: str, os_cpp: str,
                         audio_cpp: str = "") -> dict:
    game_clean = strip_c_comments(game_text)
    header_clean = strip_c_comments(bridge_header)
    bridge_clean = strip_c_comments(bridge_source)
    player_clean = strip_c_comments(player_cpp)
    player_h_clean = strip_c_comments(player_h)
    sdl_clean = strip_c_comments(sdl_cpp)

    rate_match = re.search(r"osAiSetFrequency\s*\(\s*(\d+)\s*\)", game_clean)
    game_rate = int(rate_match.group(1)) if rate_match else None
    sdk_rate_match = re.search(r"SampleRate\s*=\s*(\d+)", player_h_clean)
    sdk_rate = int(sdk_rate_match.group(1)) if sdk_rate_match else None

    bridge_declared = "AudioPlayerPlayFrame" in header_clean
    bridge_defined = (
        "AudioPlayerPlayFrame" in bridge_clean and
        "audio->Play(" in bridge_clean)
    play_forwards = (
        "AudioPlayer::Play" in player_clean and "DoPlay(" in player_clean)
    sdl_s16sys = "AUDIO_S16SYS" in sdl_clean
    sdl_queue_audio = "SDL_QueueAudio" in sdl_clean
    sdl_rate_configured = (
        bool(re.search(r"want\.freq\s*=", sdl_clean)) and
        "GetSampleRate" in sdl_clean)
    sdl_channels_configured = (
        bool(re.search(r"want\.channels\s*=", sdl_clean)) and
        "mNumChannels" in sdl_clean)
    frame_bytes_expr = bool(re.search(r"frameSamples\s*<<\s*2", game_clean))
    samples_left_expr = bool(
        re.search(r"osAiGetLength\s*\(\s*\)\s*>>\s*2", game_clean))

    # os.cpp comments must stay visible for the TODO detection.
    ai_get_todo = bool(re.search(
        r"osAiGetLength\s*\([^)]*\)\s*\{[^}]*TODO[^}]*\}", os_cpp,
        re.DOTALL))
    ai_set_todo = bool(re.search(
        r"osAiSetNextBuffer\s*\([^)]*\)\s*\{[^}]*TODO[^}]*\}", os_cpp,
        re.DOTALL))
    ai_timing_implemented = not (ai_get_todo or ai_set_todo)
    resample_required = (
        game_rate is not None and sdk_rate is not None and
        game_rate != sdk_rate)
    gaps: list[str] = []
    if resample_required:
        gaps.append(f"sample-rate-mismatch-{game_rate}-vs-{sdk_rate}")
    if not ai_timing_implemented:
        gaps.append("ai-buffer-timing-stubs-todo")
    if not bridge_declared:
        gaps.append("bridge-header-missing-AudioPlayerPlayFrame")
    if not bridge_defined:
        gaps.append("bridge-source-missing-AudioPlayerPlayFrame")
    if not play_forwards:
        gaps.append("audio-player-play-forwarding-missing")
    if not (sdl_s16sys and sdl_queue_audio):
        gaps.append("sdl-output-contract-missing")
    sdk_default_backend_sdl = "AudioBackend::SDL" in strip_c_comments(
        audio_cpp) if audio_cpp else None
    ok = all((
        bridge_declared, bridge_defined, play_forwards, sdl_s16sys,
        sdl_queue_audio, sdl_rate_configured, sdl_channels_configured,
        frame_bytes_expr, samples_left_expr, game_rate is not None,
        sdk_rate is not None))
    return {
        "ok": ok,
        "game_output_rate_hz": game_rate,
        "sdk_default_rate_hz": sdk_rate,
        "resample_required": resample_required,
        "game_frame_bytes_expr_found": frame_bytes_expr,
        "game_samples_left_expr_found": samples_left_expr,
        "game_sample_format": "s16-stereo-interleaved (4 bytes/frame)",
        "bridge_declared": bridge_declared,
        "bridge_defined": bridge_defined,
        "audio_player_play_forwards_toplay": play_forwards,
        "sdl_s16sys": sdl_s16sys,
        "sdl_queue_audio": sdl_queue_audio,
        "sdl_sample_rate_configured": sdl_rate_configured,
        "sdl_channels_configured": sdl_channels_configured,
        "sdk_default_backend_sdl_in_audio_cpp": sdk_default_backend_sdl,
        "ai_timing_implemented": ai_timing_implemented,
        "osAiGetLength_todo": ai_get_todo,
        "osAiSetNextBuffer_todo": ai_set_todo,
        "blocking_gaps": gaps,
    }


def _read(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def run_probe(repo: Path = REPO_DEFAULT,
              sssv_pin: Path = SSSV_PIN_DEFAULT,
              lus_pin: Path = LUS_PIN_DEFAULT,
              map_path: Path | None = None,
              diag_log: Path | None = None) -> dict:
    repo = Path(repo)
    sssv_pin = Path(sssv_pin)
    lus_pin = Path(lus_pin)
    stage_text = _read(repo / "switch" / "native" / "tools" /
                       "stage_game_sources.py")
    stubs_path = repo / "switch" / "native" / "src" / "al_stubs.c"
    stubs_text = _read(stubs_path)
    fatal = sorted(set(re.findall(r'AUDIO_UNEXPECTED\("(\w+)"\)',
                                  stubs_text)))
    stub_defs = extract_definitions(stubs_text)
    runtime_noops = sorted(set(stub_defs) - set(fatal))
    fatal_missing = sorted(set(REQUIRED_SYNTH_FATAL_STUBS) - set(fatal))

    audio_mgr = _read(sssv_pin / "src.us" / "core" / "audiomgr.c")
    csplayer = _read(sssv_pin / "src.us" / "libultra" / "audio" /
                     "csplayer.c")
    thread6 = _read(sssv_pin / "src.us" / "core" / "thread6.c")
    stage_gate = (
        "initialise_audio((s32 *)&D_80286328);" in stage_text and
        "SSSV_NATIVE audio=disabled reason=n07-deferred" in stage_text and
        "gAudioInitialized == 0" in stage_text)
    pin_gate = (
        "static s32 gAudioInitialized = 0;" in audio_mgr and
        "if (gAudioInitialized == 0)" in audio_mgr and
        "void initialise_audio(s32 *arg0)" in audio_mgr)
    pin_call_present = "initialise_audio((s32 *)&D_80286328);" in thread6
    audio_disabled = {
        "ok": (stage_gate and pin_gate and not fatal_missing),
        "initialise_call_removed": stage_gate,
        "audio_disabled_marker": "SSSV_NATIVE audio=disabled reason=n07-deferred"
                                 in stage_text,
        "g_audio_initialized_zero_guard": pin_gate,
        "pinned_thread6_initialise_call_present": pin_call_present,
        "synth_stub_fatal_missing": fatal_missing,
    }

    libaudio_header = _read(sssv_pin / "include" / "2.0I" / "PR" /
                            "libaudio.h")
    sdk_note = _read(sssv_pin / "lib" / "libultra_rom.md")
    archive = analyze_archive(sssv_pin / "lib" / "libultra_rom.a")
    yaml_text = _read(sssv_pin / "sssv.us.yaml")
    symbols_text = _read(sssv_pin / "symbol_addrs.us.txt")
    asp_sizes: dict[str, str] = {}
    for name in ("aspMainText", "aspMainData"):
        match = re.search(
            r"\b" + name + r"(?:Start)?\s*=.*?size:(0x[0-9A-Fa-f]+)",
            symbols_text)
        if match:
            asp_sizes[name] = match.group(1)
    archive["asp_main_text_in_rom_config"] = "textbin, aspMainText" in yaml_text
    archive["asp_main_data_in_rom_config"] = (
        "rodatabin, aspMainData" in yaml_text)
    archive["asp_main_sizes"] = asp_sizes
    archive["pin_audio_source_files"] = sorted(
        str(path.relative_to(sssv_pin)).replace("\\", "/")
        for path in (sssv_pin / "src.us" / "libultra" / "audio").glob("*.*")
    ) if (sssv_pin / "src.us" / "libultra" / "audio").is_dir() else []

    symbols = analyze_symbol_boundary(
        {"core/audiomgr.c": audio_mgr,
         "libultra/audio/csplayer.c": csplayer}, stubs_text)

    bridge_header = _read(lus_pin / "include" / "libultraship" / "bridge" /
                          "audiobridge.h")
    bridge_source = _read(lus_pin / "src" / "libultraship" / "bridge" /
                          "audiobridge.cpp")
    player_cpp = _read(lus_pin / "src" / "ship" / "audio" /
                       "AudioPlayer.cpp")
    player_h = _read(lus_pin / "include" / "ship" / "audio" /
                     "AudioPlayer.h")
    sdl_cpp = _read(lus_pin / "src" / "ship" / "audio" /
                    "SDLAudioPlayer.cpp")
    audio_cpp = _read(lus_pin / "src" / "ship" / "audio" / "Audio.cpp")
    os_cpp = _read(lus_pin / "src" / "libultraship" / "libultra" / "os.cpp")
    pcm = analyze_pcm_contract(
        game_text=audio_mgr, bridge_header=bridge_header,
        bridge_source=bridge_source, player_cpp=player_cpp,
        player_h=player_h, sdl_cpp=sdl_cpp, os_cpp=os_cpp,
        audio_cpp=audio_cpp)
    bridge_referenced_by_game = (
        "AudioPlayerPlayFrame" in audio_mgr or
        "AudioPlayerPlayFrame" in csplayer or
        "AudioPlayerPlayFrame" in stage_text)

    map_evidence = None
    if map_path is not None and Path(map_path).is_file():
        map_text = _read(Path(map_path))
        bridge_symbol = "_ZN4Ship11AudioPlayer4PlayEPKhm"
        discarded_at = map_text.find("Discarded input sections")
        memory_at = map_text.find("Memory Configuration")
        in_discard = (
            discarded_at >= 0 and
            bridge_symbol in map_text[discarded_at:
                                      memory_at if memory_at > 0 else None])
        map_evidence = {
            "path": str(map_path),
            "audio_player_play_symbol": bridge_symbol,
            "play_in_discarded_sections": in_discard,
            "bridge_play_reachable": not in_discard,
        }

    backend_init = {"observed": False, "source": None}
    if diag_log is not None and Path(diag_log).is_file():
        diag_text = _read(Path(diag_log))
        enter = "LUS_AUDIO_ENTER" in diag_text
        returned = bool(re.search(r"LUS_AUDIO_RETURN value=1\b", diag_text))
        backend_init = {
            "observed": bool(enter and returned),
            "source": str(diag_log),
            "LUS_AUDIO_ENTER_present": enter,
            "LUS_AUDIO_RETURN_value_1": returned,
        }

    stages = {
        "backend_initialized": backend_init,
        "pcm_generated": False,
        "pcm_submitted_to_bridge": False,
        "audible": "not-tested-no-capture-sysmodule",
        "notes": [
            "LUS InitAudio checkpoint only proves SDK audio backend init.",
            "initialise_audio is skipped (gAudioInitialized stays 0); no AL "
            "synth frames are generated or submitted.",
            "Audible output was not captured; SysDVR remains deferred.",
        ],
    }

    licensing = {
        "libaudio_header_proprietary": scan_proprietary_header(
            libaudio_header),
        "libaudio_header": "include/2.0I/PR/libaudio.h",
        "sdk_archive_provenance": (
            "IRIX v2.0I" in sdk_note or "2.0I" in sdk_note),
        "sdk_archive_note": "lib/libultra_rom.md",
        "reuse_research": REUSE_RESEARCH,
    }
    blockers = [
        "SGI proprietary 2.0I headers/AL library (no reusable license)",
        "MIPS big-endian libultra_rom.a synthesizer/executor has no "
        "licensed native source",
        "ROM-resident aspMain RSP microcode is not authored or licensed "
        "for reuse",
        "no CPU-side Acmd executor/mixer exists on the native route",
        "SDK default output rate 44100 Hz vs game 32000 Hz needs resampling "
        "or explicit device rate configuration",
        "SDK osAiSetNextBuffer/osAiGetLength AI buffer timing are TODO stubs",
        "AudioPlayerPlayFrame bridge is unused/discarded in production link",
    ]
    checks = {
        "audio_disabled": audio_disabled["ok"],
        "symbols": symbols["ok"],
        "archive": archive["ok"],
        "pcm_contract": pcm["ok"],
        "bridge_unused_by_game": not bridge_referenced_by_game,
        "proprietary_header_recorded": licensing["libaudio_header_proprietary"],
        "sdk_archive_provenance_recorded": licensing["sdk_archive_provenance"],
    }
    return {
        "ok": all(checks.values()),
        "checks": checks,
        "audio_disabled": audio_disabled,
        "symbols": symbols,
        "stubs": {
            "path": str(stubs_path),
            "definitions": stub_defs,
            "fatal": fatal,
            "runtime_noops": runtime_noops,
            "required_synth_fatal": list(REQUIRED_SYNTH_FATAL_STUBS),
            "fatal_missing": fatal_missing,
        },
        "archive": archive,
        "pcm": pcm,
        "licensing": licensing,
        "stages": stages,
        "map_evidence": map_evidence,
        "bridge_referenced_by_game": bridge_referenced_by_game,
        "blocking_gaps": pcm["blocking_gaps"],
        "blockers": blockers,
        "decision": "N07 remains disabled; do not call initialise_audio "
                    "until a licensed/original CPU Acmd executor and PCM "
                    "rate contract are implemented and host-verified.",
    }


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=str(REPO_DEFAULT))
    parser.add_argument("--sssv", default=str(SSSV_PIN_DEFAULT))
    parser.add_argument("--lus", default=str(LUS_PIN_DEFAULT))
    parser.add_argument("--map", default="")
    parser.add_argument("--diag-log", default="")
    parser.add_argument("--out", default="")
    args = parser.parse_args(argv)
    report = run_probe(
        Path(args.repo), Path(args.sssv), Path(args.lus),
        Path(args.map) if args.map else None,
        Path(args.diag_log) if args.diag_log else None)
    text = json.dumps(report, indent=2, sort_keys=True)
    if args.out:
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    print(text)
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
