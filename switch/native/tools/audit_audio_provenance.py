#!/usr/bin/env python3
"""Automated audio provenance and clean-room replacement audit for SSSV-NX.

Checks that the optional native audio path uses the independently authored,
MIT-licensed ALCSPlayer (switch/native/src/audio_al_csplayer.c) and cannot
silently reintroduce the proprietary pinned SGI csplayer.c through CMake globs,
source staging, stale build objects/dependencies, static archives, link maps or
ELF/NRO outputs. Also checks that project audio sources carry no proprietary
notice text or embedded ROM header/segment data, that no binary/ROM/audio
artifact is committed, and that the audio-enabled ELF/NRO carry the fixed
clean-room marker string.

Read-only; exits non-zero on any issue. No ROM data is read or printed.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

REPO_DEFAULT = Path(__file__).resolve().parents[3]

# Any filename/token containing "csplayer" is forbidden unless it is exactly
# one of the project-owned clean-room audio_al_csplayer artifacts.
PROJECT_CSPLAYER_TOKENS = frozenset((
    "audio_al_csplayer.c",
    "audio_al_csplayer.c.o",
    "audio_al_csplayer.c.obj",
    "audio_al_csplayer.c.o.d",
    "audio_al_csplayer.c.obj.d",
    "audio_al_csplayer.c.d",
    "audio_al_csplayer.o",
    "audio_al_csplayer.obj",
    "audio_al_csplayer.o.d",
    "audio_al_csplayer.obj.d",
    "audio_al_csplayer.d",
    # Public AL type name and the fixed clean-room marker/error identifiers
    # are project terms, not proprietary source references.
    "alcsplayer",
    "sssv_native_alcsplayer_cleanroom_v1",
    "alcsp-event-loop",
    "alcsp-new-invalid",
    "alcsp-new-alloc",
    "alcsp-registry-full",
))
CSPLAYER_TOKEN_RE = re.compile(r"(?i)[A-Za-z0-9_.-]*csplayer[A-Za-z0-9_.-]*")
CLEANROOM_MARKER = b"SSSV_NATIVE_ALCSPLAYER_CLEANROOM_V1"

# Symbols present only in the pinned proprietary implementation (recorded in
# the Session 57 licensing audit). Used to detect stale objects/archives/maps/
# ELFs even when debug source paths are absent.
FORBIDDEN_LEGACY_SYMBOL_RE = re.compile(
    r"__(?:CSPHandleMIDIMsg|CSPHandleNextSeqEvent|CSPVoiceHandler|"
    r"CSPRepostEvent|CSPPostNextSeqEvent|setUsptFromTempo)|"
    r"func_801352E8|func_80135518")

PROPRIETARY_NOTICE_MARKERS = (
    "unpublished proprietary",
    "silicon graphics",
)

# Kept for source-text/raw-source checks only; arbitrary 4-byte binary scans
# are avoided because of random-collision false positives. Final binary payload
# absence is covered by audit_runtime_payload.py's 192-anchor ELF/NRO/object
# audit.
ROM_HEADER_MAGICS = (
    bytes.fromhex("80371240"),
    bytes.fromhex("37804012"),
    bytes.fromhex("40123780"),
    bytes.fromhex("12408037"),
)

NEW_MIT_FILES = (
    "switch/native/compat/sssvnx_al_audio.h",
    "switch/native/src/audio_al_seq_common.c",
    "switch/native/src/audio_al_csplayer.c",
    "switch/native/src/audio_al_music_bridge.c",
)

# Project-owned audio runtime/header surface that must stay clear of pinned
# SDK audio headers and proprietary source. audio_task.c (OSScTask ABI check)
# is intentionally tracked separately as remaining open scope.
CORE_AUDIO_FILES = (
    "switch/native/compat/sssvnx_al_audio.h",
    "switch/native/compat/sssvnx_audio_hooks.h",
    "switch/native/compat/PR/ultratypes.h",
    "switch/native/src/audio_al_internal.h",
    "switch/native/src/audio_al_core.c",
    "switch/native/src/audio_al_bank.c",
    "switch/native/src/audio_al_cseq.c",
    "switch/native/src/audio_al_seq_common.c",
    "switch/native/src/audio_al_player.c",
    "switch/native/src/audio_al_csplayer.c",
    "switch/native/src/audio_al_music_bridge.c",
    "switch/native/src/audio_al_synth.c",
    "switch/native/src/audio_mixer.c",
    "switch/native/src/audio_mixer.h",
    "switch/native/src/audio_ai.c",
    "switch/native/src/audio_ai.h",
    "switch/native/src/audio_bridge.cpp",
    "switch/native/src/audio_bridge.h",
)

REMAINING_SDK_HEADER_FILES = (
    "switch/native/src/audio_task.c",
)

STANDARD_HEADERS = frozenset((
    "switch.h", "stddef.h", "stdint.h", "stdbool.h", "stdarg.h", "stdio.h",
    "stdlib.h", "string.h", "strings.h", "math.h", "limits.h", "float.h",
    "pthread.h", "assert.h", "inttypes.h", "errno.h", "stdatomic.h", "time.h",
    "ctype.h", "cstdio", "cstdint", "cstddef", "cstring", "cmath", "climits",
    "cassert", "chrono", "mutex", "atomic",
    "libultraship/bridge/audiobridge.h",
))

FORBIDDEN_INCLUDE_SUFFIXES = (
    ".inc", ".inc.c", ".bin", ".z64", ".a", ".o", ".obj",
)
FORBIDDEN_INCLUDE_NAMES = (
    "PR/libaudio.h", "libaudio.h", "seqp.h", "cseq.h", "ultra64.h",
    "PR/sched.h", "pitch.h",
)
FORBIDDEN_ROM_SYMBOL_RE = re.compile(
    r"\b_(?:alBankFile\d|alTable\d|alSeqFile)SegmentRom(?:Start|End)\b|"
    r"\baspMainTextStart\b|\bincbin\b|#\s*embed\b")

REQUIRED_AUDIO_CMAKE_SOURCES = (
    "src/audio_al_core.c",
    "src/audio_al_bank.c",
    "src/audio_al_cseq.c",
    "src/audio_al_seq_common.c",
    "src/audio_al_player.c",
    "src/audio_al_csplayer.c",
    "src/audio_al_music_bridge.c",
    "src/audio_al_synth.c",
    "src/audio_mixer.c",
    "src/audio_ai.c",
    "src/sched_audio_route.c",
)

REPO_FORBIDDEN_SUFFIXES = (
    ".z64", ".n64", ".wav", ".a", ".o", ".obj", ".nro", ".elf", ".map",
    ".bin", ".inc", ".inc.c", ".sav",
)


def _read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


_ALLOWED_CSPLAYER_SORTED = tuple(sorted(PROJECT_CSPLAYER_TOKENS,
                                         key=len, reverse=True))


def find_forbidden_csplayer_tokens(text: str) -> list[str]:
    hits: list[str] = []
    for match in CSPLAYER_TOKEN_RE.finditer(text):
        token = match.group(0).strip(".-")
        if not token:
            continue
        low = token.lower()
        if low in PROJECT_CSPLAYER_TOKENS:
            continue
        # Binary dependency logs (e.g. .ninja_deps) store length-prefixed
        # paths without a NUL separator; the next record byte can directly
        # follow a valid project object name. Allow at most two trailing bytes
        # after an exact project token, while prefix variants (my_audio_al_...)
        # and embedded extra csplayer tokens remain forbidden.
        allowed_ok = False
        for allowed in _ALLOWED_CSPLAYER_SORTED:
            if low.startswith(allowed) and len(low) <= len(allowed) + 2:
                if "csplayer" not in low[len(allowed):]:
                    allowed_ok = True
                break
        if allowed_ok:
            continue
        if token not in hits:
            hits.append(token)
    return hits


def _text_forbidden_hits(text: str) -> list[tuple[str, str]]:
    hits: list[tuple[str, str]] = []
    for token in find_forbidden_csplayer_tokens(text):
        hits.append(("proprietary_csplayer_reference", token))
    m = FORBIDDEN_LEGACY_SYMBOL_RE.search(text)
    if m:
        hits.append(("legacy_proprietary_symbol", m.group(0)))
    return hits


def _binary_forbidden_hits(data: bytes) -> list[tuple[str, str]]:
    text = data.decode("latin-1", "replace")
    return _text_forbidden_hits(text)


def _repo_root_from_path(path: Path, rel: str) -> Path:
    candidate = path.resolve()
    for _ in Path(rel).parts:
        candidate = candidate.parent
    return candidate


def _scan_source_file(path: Path, rel: str, repo_root: Path,
                      visited: set[Path], issues: list[str]) -> None:
    try:
        resolved = path.resolve(strict=True)
    except OSError as exc:
        issues.append(f"{rel}: unreadable ({exc})")
        return
    if resolved in visited:
        return
    visited.add(resolved)
    try:
        data = resolved.read_bytes()
    except OSError as exc:
        issues.append(f"{rel}: unreadable ({exc})")
        return
    if b"\x00" in data:
        issues.append(f"{rel}: non-text/NUL bytes in production audio source")
    text = data.decode("utf-8", "replace")
    lower = text.lower()
    for marker in PROPRIETARY_NOTICE_MARKERS:
        if marker in lower:
            issues.append(f"{rel}: proprietary notice marker '{marker}'")
    for magic in ROM_HEADER_MAGICS:
        if magic in data:
            issues.append(f"{rel}: embedded ROM header magic {magic.hex()}")
    if FORBIDDEN_ROM_SYMBOL_RE.search(text):
        issues.append(f"{rel}: ROM data/segment/include reference")
    for token in find_forbidden_csplayer_tokens(text):
        issues.append(f"{rel}: proprietary csplayer reference '{token}'")
    if FORBIDDEN_LEGACY_SYMBOL_RE.search(text):
        issues.append(f"{rel}: legacy proprietary symbol reference")
    includes = re.findall(r'#include\s*[<"]([^>"]+)[>"]', text)
    src_root = (repo_root / "switch" / "native" / "src").resolve()
    compat_root = (repo_root / "switch" / "native" / "compat").resolve()
    allowed_roots = (src_root, compat_root)
    for header in includes:
        norm = header.replace("\\", "/")
        if norm in STANDARD_HEADERS:
            continue
        if (norm.startswith("/") or
                re.match(r"^[A-Za-z]:", norm) or
                ".." in norm.split("/")):
            issues.append(f"{rel}: escaping/absolute include '{norm}'")
            continue
        if (norm in FORBIDDEN_INCLUDE_NAMES or
                any(norm.endswith(suffix)
                    for suffix in FORBIDDEN_INCLUDE_SUFFIXES)):
            issues.append(f"{rel}: disallowed SDK/data include '{norm}'")
            continue
        if norm == "PR/ultratypes.h":
            candidate = compat_root / norm
            if not candidate.is_file():
                issues.append(f"{rel}: missing compat include '{norm}'")
            else:
                _scan_source_file(candidate, str(
                    candidate.relative_to(repo_root.resolve())
                ).replace("\\", "/"), repo_root, visited, issues)
            continue
        candidates = (
            path.parent / norm,
            compat_root / norm,
            src_root / norm,
        )
        chosen = None
        for candidate in candidates:
            if candidate.is_file():
                chosen = candidate
                break
        if chosen is None:
            issues.append(f"{rel}: unresolved/non-project include '{norm}'")
            continue
        try:
            resolved_candidate = chosen.resolve(strict=True)
            resolved_candidate.relative_to(repo_root.resolve())
        except (ValueError, OSError) as exc:
            issues.append(
                f"{rel}: include escapes project tree '{norm}' ({exc})")
            continue
        if not any(resolved_candidate.is_relative_to(root)
                   for root in allowed_roots):
            issues.append(
                f"{rel}: include outside switch/native src/compat '{norm}'")
            continue
        nested_rel = str(resolved_candidate.relative_to(
            repo_root.resolve())).replace("\\", "/")
        _scan_source_file(resolved_candidate, nested_rel, repo_root,
                          visited, issues)
    if rel in {p.replace("\\", "/") for p in NEW_MIT_FILES}:
        if "SPDX-License-Identifier: MIT" not in text:
            issues.append(f"{rel}: missing SPDX-License-Identifier: MIT")


def scan_source_file(path: Path, rel: str,
                     repo_root: Path | None = None) -> list[str]:
    """Check one project-owned audio source/header for provenance issues."""
    if repo_root is None:
        repo_root = _repo_root_from_path(path, rel)
    issues: list[str] = []
    _scan_source_file(path, rel.replace("\\", "/"), Path(repo_root).resolve(),
                      set(), issues)
    return list(dict.fromkeys(issues))


def _tracked_repo_files(repo: Path) -> list[Path] | None:
    try:
        proc = subprocess.run(
            ["git", "-C", str(repo), "ls-files", "-z"],
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=30)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if proc.returncode != 0:
        return None
    out: list[Path] = []
    for raw in proc.stdout.split(b"\x00"):
        if not raw:
            continue
        try:
            name = raw.decode("utf-8")
        except UnicodeDecodeError:
            name = raw.decode("utf-8", "replace")
        out.append(repo / name)
    return out


def _walk_repo_files(repo: Path) -> list[Path]:
    skip_dirs = {".git", "out", "rom", "node_modules", "__pycache__"}
    out: list[Path] = []
    for root, dirs, files in os.walk(repo):
        dirs[:] = [d for d in dirs if d not in skip_dirs]
        for name in files:
            out.append(Path(root) / name)
    return out


def audit_sources(repo: Path) -> dict:
    repo = Path(repo).resolve()
    issues: list[str] = []
    missing: list[str] = []
    scan_files = list(dict.fromkeys(CORE_AUDIO_FILES + NEW_MIT_FILES))
    # Also scan any newly added project audio source/header so a renamed
    # module cannot dodge the fixed list.
    for pattern_root, pattern, exclude in (
            (repo / "switch" / "native" / "src", "audio_*.c",
             {"audio_task.c"}),
            (repo / "switch" / "native" / "src", "audio_*.h", set()),
            (repo / "switch" / "native" / "compat", "sssvnx_*audio*.h", set())):
        if pattern_root.is_dir():
            for p in sorted(pattern_root.glob(pattern)):
                if p.name in exclude:
                    continue
                rel = str(p.relative_to(repo)).replace("\\", "/")
                if rel not in scan_files:
                    scan_files.append(rel)
    for rel in scan_files:
        p = repo / rel
        if not p.is_file():
            missing.append(rel)
            issues.append(f"{rel}: required project audio file missing")
            continue
        issues.extend(scan_source_file(p, rel, repo))
    source_issues = list(dict.fromkeys(issues))

    remaining: dict[str, list[str]] = {}
    for rel in REMAINING_SDK_HEADER_FILES:
        p = repo / rel
        if p.is_file():
            text = _read_text(p)
            incs = sorted(set(re.findall(
                r'#include\s*[<"](ultra64\.h|PR/sched\.h|PR/libaudio\.h|'
                r'seqp\.h|cseq\.h|PR/os\.h)[>"]', text)))
            if incs:
                remaining[rel] = incs

    # Repository-wide check: no ROM/audio/binary artifacts committed.
    committed_bad: list[str] = []
    files = _tracked_repo_files(repo)
    if files is None:
        files = _walk_repo_files(repo)
    for p in files:
        name = p.name.lower()
        if name.endswith(REPO_FORBIDDEN_SUFFIXES):
            try:
                rel = str(p.resolve().relative_to(repo)).replace("\\", "/")
            except (ValueError, OSError):
                rel = str(p)
            committed_bad.append(rel)
    committed_bad = sorted(set(committed_bad))
    artifact_issues = [
        f"forbidden binary/ROM/audio artifact in repository: {x}"
        for x in committed_bad
    ]
    all_issues = sorted(set(source_issues + artifact_issues))
    check = {
        "core_files_present": not missing,
        "clean_room_sources_no_proprietary": not source_issues,
        "remaining_sdk_header_dependencies_recorded": all(
            (repo / rel).is_file()
            for rel in REMAINING_SDK_HEADER_FILES),
        "no_committed_binary_rom_audio": not committed_bad,
    }
    return {
        "ok": not all_issues,
        "checks": check,
        "issues": all_issues,
        "missing": sorted(set(missing)),
        "remaining_open_scope_headers": remaining,
    }


def _strip_cmake_comments(text: str) -> str:
    """Remove CMake # line comments while respecting quoted strings."""
    lines: list[str] = []
    for line in text.splitlines():
        out: list[str] = []
        in_quote = False
        i = 0
        while i < len(line):
            ch = line[i]
            if ch == "\\" and in_quote and i + 1 < len(line):
                out.append(ch)
                out.append(line[i + 1])
                i += 2
                continue
            if ch == '"':
                in_quote = not in_quote
                out.append(ch)
                i += 1
                continue
            if ch == "#" and not in_quote:
                break
            out.append(ch)
            i += 1
        lines.append("".join(out))
    return "\n".join(lines)


def _cmake_guard_block(text: str, guard_regex: str) -> str | None:
    lines = text.splitlines()
    start_index = None
    for idx, line in enumerate(lines):
        if re.search(guard_regex, line):
            start_index = idx
            break
    if start_index is None:
        return None
    depth = 0
    block: list[str] = []
    for line in lines[start_index:]:
        block.append(line)
        stripped = line.strip()
        if re.match(r"if\s*\(", stripped, re.I):
            depth += 1
        elif re.match(r"endif\s*\(", stripped, re.I):
            depth -= 1
            if depth == 0:
                return "\n".join(block)
    return None


def _cmake_audio_target_sources(stripped: str) -> list[str] | None:
    for match in re.finditer(
            r"target_sources\s*\(\s*sssvnx_libultra_compat\s+PRIVATE\s+"
            r"([^)]*)\)", stripped, re.S):
        body = match.group(1)
        if "src/audio_al_core.c" in body:
            return re.findall(r"src/[A-Za-z0-9_./-]+", body)
    return None


def audit_cmake(cmake_text: str) -> dict:
    issues: list[str] = []
    stripped = _strip_cmake_comments(cmake_text)
    glob_exclude = re.search(
        r'list\s*\(\s*FILTER\s+SSSVNX_SSSV_ALL_SOURCES\s+EXCLUDE\s+REGEX'
        r'\s+' + re.escape('"/src\\\\.us/libultra/audio/"') +
        r'\s*\)', stripped)
    staged_exclude = re.search(
        r'list\s*\(\s*FILTER\s+SSSVNX_SSSV_ALL_SOURCES\s+EXCLUDE\s+REGEX'
        r'\s+' + re.escape(
            '"${SSSVNX_GAME_STAGE_DIR}/src\\\\.us/libultra/audio/"') +
        r'\s*\)', stripped)
    if glob_exclude is None:
        issues.append("cmake: missing recursive glob libultra/audio exclusion")
    if staged_exclude is None:
        issues.append("cmake: missing staged libultra/audio exclusion filter")
    guard_re = (r'if\s*\(\s*EXISTS\s+"\$\{SSSVNX_GAME_STAGE_DIR\}/'
                r'src\.us/libultra/audio/csplayer\.c"\s*\)')
    guard_block = _cmake_guard_block(stripped, guard_re)
    guard_fatal = (
        guard_block is not None and
        re.search(r'message\s*\(\s*FATAL_ERROR\b', guard_block) is not None and
        "proprietary staged source present" in guard_block)
    if guard_block is None:
        issues.append("cmake: missing staged csplayer.c rejection guard")
    elif not guard_fatal:
        issues.append(
            "cmake: staged csplayer rejection guard is not a fatal message")
    # Reject stray proprietary references outside the explicit guard block.
    text_without_guard = stripped
    if guard_block is not None:
        text_without_guard = stripped.replace(guard_block, "", 1)
    for token in find_forbidden_csplayer_tokens(text_without_guard):
        issues.append(
            f"cmake: proprietary csplayer path outside reject guard "
            f"('{token}')")
    # Game audio source set must contain only the original audiomgr.c.
    m = re.search(
        r"set\s*\(\s*SSSVNX_SSSV_AUDIO_SOURCES\b(.*?)\)", stripped, re.S)
    if not m:
        issues.append("cmake: SSSVNX_SSSV_AUDIO_SOURCES set block missing")
        audio_set_clean = False
    else:
        tokens = re.findall(r'"([^"]+)"', m.group(1))
        audio_set_clean = tokens == ["${SSSVNX_SSSV_SRC}/src.us/core/audiomgr.c"]
        if not audio_set_clean:
            issues.append(
                "cmake: SSSVNX_SSSV_AUDIO_SOURCES must contain only "
                f"game audiomgr.c, got {tokens!r}")
    # The game include list must not expose the pinned AL internal/audio
    # source-header directory (seqp.h/cseq.h) to new compilation units.
    includes_match = re.search(
        r"set\s*\(\s*SSSVNX_GAME_INCLUDES\b(.*?)\)", stripped, re.S)
    includes_clean = (
        includes_match is not None and
        "libultra/audio" not in includes_match.group(1))
    if not includes_clean:
        issues.append(
            "cmake: SSSVNX_GAME_INCLUDES must not expose "
            "src.us/libultra/audio")
    # Native audio target source list must match the clean-room allowlist
    # exactly (no omitted, extra or renamed sources).
    active_sources = _cmake_audio_target_sources(stripped)
    sources_ok = False
    if active_sources is None:
        issues.append("cmake: native audio target source block missing")
    else:
        expected = set(REQUIRED_AUDIO_CMAKE_SOURCES)
        actual = set(active_sources)
        missing = sorted(expected - actual)
        extra = sorted(actual - expected)
        sources_ok = not missing and not extra
        if missing:
            issues.append(
                f"cmake: required native audio sources missing: {missing!r}")
        if extra:
            issues.append(
                f"cmake: unexpected native audio sources present: {extra!r}")
    return {
        "ok": not issues,
        "checks": {
            "recursive_glob_excludes_pinned_audio": glob_exclude is not None,
            "staged_path_excludes_pinned_audio": staged_exclude is not None,
            "staged_file_rejected": guard_fatal,
            "no_forbidden_source_input": not any(
                "proprietary csplayer" in i for i in issues),
            "game_include_list_clean": includes_clean,
            "audio_source_list_clean": audio_set_clean,
            "native_audio_sources_present": sources_ok,
        },
        "issues": list(dict.fromkeys(issues)),
    }


def audit_stage(stage: Path) -> dict:
    issues: list[str] = []
    if not stage.is_dir():
        return {"ok": False, "issues": [f"stage directory missing: {stage}"],
                "files_scanned": 0}
    scanned = 0
    for p in stage.rglob("*"):
        if not p.is_file():
            continue
        scanned += 1
        rel = str(p.relative_to(stage)).replace("\\", "/")
        for token in find_forbidden_csplayer_tokens(rel):
            issues.append(f"stage: proprietary csplayer artifact present: "
                          f"{rel} ({token})")
        suffix = p.suffix.lower()
        # Staged pinned public SDK headers (include/) legitimately mention
        # csplayer symbol names in historical declarations; scan staged game
        # source and any libultra/audio path for embedded/renamed content.
        scan_content = (
            rel.lower().startswith("src.us/") or
            "libultra/audio" in rel.lower() or
            "csplayer" in rel.lower())
        if scan_content and (suffix in (".c", ".h", ".s", ".inc") or
                             "libultra/audio" in rel.lower()):
            try:
                data = p.read_bytes()
            except OSError as exc:
                issues.append(f"stage: unreadable {rel}: {exc}")
                continue
            for kind, token in _binary_forbidden_hits(data):
                issues.append(f"stage: {rel} has {kind} '{token}'")
            if "libultra/audio" in rel.lower() or "csplayer" in rel.lower():
                text = data.decode("utf-8", "ignore").lower()
                for marker in PROPRIETARY_NOTICE_MARKERS:
                    if marker in text:
                        issues.append(
                            f"stage: {rel} has proprietary notice marker "
                            f"'{marker}'")
    return {
        "ok": not issues,
        "issues": sorted(set(issues)),
        "files_scanned": scanned,
    }


def _parse_ar_members(data: bytes) -> tuple[list[tuple[str, bytes]], list[str]]:
    errors: list[str] = []
    if data.startswith(b"!<thin>\n"):
        return [], ["thin archives are not accepted"]
    if not data.startswith(b"!<arch>\n"):
        return [], ["missing ar magic"]
    members: list[tuple[str, bytes]] = []
    string_table = b""
    pos = 8
    while pos < len(data):
        if pos + 60 > len(data):
            errors.append("truncated ar header")
            break
        header = data[pos:pos + 60]
        if header[58:60] != b"`\n":
            errors.append("invalid ar header trailer")
            break
        raw_name = header[:16].decode("ascii", "replace").strip()
        raw_size = header[48:58].decode("ascii", "replace").strip()
        try:
            size = int(raw_size)
        except ValueError:
            errors.append("non-numeric ar member size")
            break
        if size < 0 or pos + 60 + size > len(data):
            errors.append("invalid/oversized ar member size")
            break
        body_start = pos + 60
        body = data[body_start:body_start + size]
        pos = body_start + size + (size & 1)
        name = raw_name.rstrip("/")
        if raw_name == "/":
            # GNU symbol table; body is still content-scanned elsewhere.
            continue
        if raw_name == "//":
            string_table = body
            continue
        if name.startswith("#1/"):
            try:
                long_len = int(name[3:] or "0")
            except ValueError:
                errors.append("invalid ar long-name length")
                break
            if long_len < 0 or long_len > len(body):
                errors.append("invalid ar long-name bounds")
                break
            name = body[:long_len].decode("ascii", "replace").rstrip("\x00")
            body = body[long_len:]
        elif raw_name.startswith("/") and raw_name[1:].isdigit():
            offset = int(raw_name[1:])
            if offset < 0 or offset >= len(string_table):
                errors.append("invalid GNU ar long-name offset")
                break
            end = string_table.find(b"/\n", offset)
            if end < 0:
                end = string_table.find(b"\n", offset)
            if end < 0:
                end = len(string_table)
            name = string_table[offset:end].decode(
                "ascii", "replace").rstrip("\x00")
        members.append((name, body))
    return members, errors


def audit_archive(path: Path) -> list[str]:
    issues: list[str] = []
    try:
        data = path.read_bytes()
    except OSError as exc:
        return [f"archive {path}: unreadable ({exc})"]
    members, errors = _parse_ar_members(data)
    for err in errors:
        issues.append(f"archive {path.name}: {err}")
    if not data.startswith(b"!<arch>\n"):
        issues.append(f"archive {path.name}: not a valid ar archive")
    # Scan whole member payload area for forbidden names/symbols (captures
    # GNU string-table entries and member bodies). Provenance references are
    # ASCII; scan latin-1 decoded data directly.
    text = data.decode("latin-1", "replace")
    for kind, token in _text_forbidden_hits(text):
        issues.append(f"archive {path.name}: {kind} '{token}'")
    for name, body in members:
        for token in find_forbidden_csplayer_tokens(name):
            issues.append(f"archive {path.name}: forbidden member {name} "
                          f"({token})")
        for kind, token in _binary_forbidden_hits(body):
            issues.append(
                f"archive {path.name}: member {name} has {kind} '{token}'")
    return sorted(set(issues))


def audit_build_dir(build_dir: Path) -> dict:
    issues: list[str] = []
    if not build_dir.is_dir():
        return {"ok": False, "issues": [f"build dir missing: {build_dir}"],
                "files_scanned": 0}
    files_scanned = 0
    metadata_names = {
        "build.ninja", "compile_commands.json", "CMakeCache.txt",
        ".ninja_deps", ".ninja_log",
    }
    for p in build_dir.rglob("*"):
        if not p.is_file():
            continue
        files_scanned += 1
        rel = str(p.relative_to(build_dir)).replace("\\", "/")
        forbidden_names = find_forbidden_csplayer_tokens(rel)
        if forbidden_names:
            issues.append(f"build: stale proprietary csplayer file: {rel}")
            continue
        name = p.name
        suffix = p.suffix.lower()
        try:
            if name in metadata_names or suffix in (".d", ".rsp"):
                text = p.read_bytes().decode("latin-1", "replace")
                for kind, token in _text_forbidden_hits(text):
                    issues.append(
                        f"build: {rel} references {kind} '{token}'")
            if suffix == ".a":
                issues.extend(audit_archive(p))
            elif suffix in (".o", ".obj", ".elf", ".nro"):
                data = p.read_bytes()
                for kind, token in _binary_forbidden_hits(data):
                    issues.append(f"build: object {rel} has {kind} '{token}'")
        except OSError as exc:
            issues.append(f"build: unreadable {rel}: {exc}")
    return {
        "ok": not issues,
        "issues": sorted(set(issues)),
        "files_scanned": files_scanned,
    }


def audit_map(map_path: Path, expect_native_player: bool) -> dict:
    issues: list[str] = []
    if not map_path.is_file():
        return {"ok": False, "issues": [f"map missing: {map_path}"]}
    try:
        text = map_path.read_bytes().decode("latin-1", "replace")
    except OSError as exc:
        return {"ok": False, "issues": [f"map unreadable: {map_path}: {exc}"]}
    for kind, token in _text_forbidden_hits(text):
        issues.append(f"map {map_path.name}: {kind} '{token}'")
    project_marker = ("audio_al_csplayer.c" in text or
                      "sssv_al_csp_reset" in text)
    bridge_marker = ("audio_al_music_bridge.c" in text or
                     "sssv_al_music_bridge_install" in text)
    if expect_native_player:
        if not project_marker:
            issues.append("map: project audio_al_csplayer module not present")
        if not bridge_marker:
            issues.append("map: project audio_al_music_bridge module not present")
    return {
        "ok": not issues,
        "issues": issues,
        "project_player_present": project_marker,
        "project_bridge_present": bridge_marker,
    }


def audit_nro(nro_path: Path, expect_native_player: bool) -> dict:
    issues: list[str] = []
    if not nro_path.is_file():
        return {"ok": False, "issues": [f"nro missing: {nro_path}"]}
    try:
        data = nro_path.read_bytes()
    except OSError as exc:
        return {"ok": False, "issues": [f"nro unreadable: {nro_path}: {exc}"]}
    if len(data) < 20 or data[16:20] != b"NRO0":
        issues.append(f"nro {nro_path.name}: missing NRO0 header magic")
    for kind, token in _binary_forbidden_hits(data):
        issues.append(f"nro {nro_path.name}: {kind} '{token}'")
    marker_present = CLEANROOM_MARKER in data
    if expect_native_player and not marker_present:
        issues.append("nro: clean-room audio player marker absent")
    return {
        "ok": not issues,
        "issues": issues,
        "cleanroom_marker_present": marker_present,
        "bytes": len(data),
    }


def audit_elf(elf_path: Path, expect_native_player: bool) -> dict:
    issues: list[str] = []
    if not elf_path.is_file():
        return {"ok": False, "issues": [f"elf missing: {elf_path}"]}
    try:
        data = elf_path.read_bytes()
    except OSError as exc:
        return {"ok": False, "issues": [f"elf unreadable: {elf_path}: {exc}"]}
    if not data.startswith(b"\x7fELF"):
        issues.append(f"elf {elf_path.name}: not an ELF file")
    for kind, token in _binary_forbidden_hits(data):
        issues.append(f"elf {elf_path.name}: {kind} '{token}'")
    player_marker = (b"audio_al_csplayer.c" in data or
                     b"sssv_al_csp_reset" in data)
    bridge_marker = (b"audio_al_music_bridge.c" in data or
                     b"sssv_al_music_bridge_install" in data)
    clean_marker = CLEANROOM_MARKER in data
    if expect_native_player:
        if not player_marker:
            issues.append("elf: project clean-room audio player marker absent")
        if not bridge_marker:
            issues.append("elf: project audio music bridge marker absent")
        if not clean_marker:
            issues.append("elf: fixed clean-room audio marker absent")
    return {
        "ok": not issues,
        "issues": issues,
        "project_player_marker_present": player_marker,
        "project_bridge_marker_present": bridge_marker,
        "cleanroom_marker_present": clean_marker,
        "bytes": len(data),
    }


def run_audit(*, repo: Path, sssv_pin: Path | None = None,
              build_dir: Path | None = None, stage_dir: Path | None = None,
              elf: Path | None = None, map_path: Path | None = None,
              nro: Path | None = None, expect_native_player: bool = False) -> dict:
    repo = Path(repo)
    sources = audit_sources(repo)
    cmake_path = repo / "switch" / "native" / "CMakeLists.txt"
    cmake = audit_cmake(_read_text(cmake_path)) if cmake_path.is_file() else {
        "ok": False, "issues": [f"cmake missing: {cmake_path}"],
        "checks": {},
    }
    stage = audit_stage(Path(stage_dir)) if stage_dir is not None else {
        "ok": True, "issues": [], "files_scanned": 0}
    build = audit_build_dir(Path(build_dir)) if build_dir is not None else {
        "ok": True, "issues": [], "files_scanned": 0}
    map_report = audit_map(Path(map_path), expect_native_player) \
        if map_path is not None else {
        "ok": True, "issues": [], "project_player_present": None,
        "project_bridge_present": None}
    elf_report = audit_elf(Path(elf), expect_native_player) \
        if elf is not None else {
        "ok": True, "issues": [], "project_player_marker_present": None,
        "project_bridge_marker_present": None,
        "cleanroom_marker_present": None, "bytes": 0}
    nro_report = audit_nro(Path(nro), expect_native_player) \
        if nro is not None else {
        "ok": True, "issues": [], "cleanroom_marker_present": None,
        "bytes": 0}
    requirements_issues: list[str] = []
    if expect_native_player:
        required = {
            "--build-dir": build_dir,
            "--stage": stage_dir,
            "--elf": elf,
            "--map": map_path,
            "--nro": nro,
        }
        for label, value in required.items():
            if value is None:
                requirements_issues.append(
                    f"requirements: {label} is required with "
                    "--expect-native-player")
    requirements = {"ok": not requirements_issues,
                    "issues": requirements_issues}
    pin_report = {"sssv_pin": str(sssv_pin) if sssv_pin else None,
                  "read_only": True}
    if sssv_pin is not None:
        pin_report["pinned_csplayer_present_out_of_tree"] = (
            Path(sssv_pin) / "src.us" / "libultra" / "audio" / "csplayer.c"
        ).is_file()
    sections = {
        "sources": sources,
        "cmake": cmake,
        "stage": stage,
        "build": build,
        "map": map_report,
        "elf": elf_report,
        "nro": nro_report,
        "requirements": requirements,
    }
    all_issues: list[str] = []
    for section in sections.values():
        all_issues.extend(section.get("issues", []))
    ok = all(section.get("ok", False) for section in sections.values())
    return {
        "ok": ok,
        "expect_native_player": expect_native_player,
        "sections": sections,
        "pin": pin_report,
        "issues": sorted(set(all_issues)),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=str(REPO_DEFAULT))
    parser.add_argument("--sssv", default="")
    parser.add_argument("--build-dir", default="")
    parser.add_argument("--stage", default="")
    parser.add_argument("--elf", default="")
    parser.add_argument("--map", default="")
    parser.add_argument("--nro", default="")
    parser.add_argument("--expect-native-player", action="store_true")
    parser.add_argument("--out", default="")
    args = parser.parse_args(argv)
    report = run_audit(
        repo=Path(args.repo),
        sssv_pin=Path(args.sssv) if args.sssv else None,
        build_dir=Path(args.build_dir) if args.build_dir else None,
        stage_dir=Path(args.stage) if args.stage else None,
        elf=Path(args.elf) if args.elf else None,
        map_path=Path(args.map) if args.map else None,
        nro=Path(args.nro) if args.nro else None,
        expect_native_player=args.expect_native_player,
    )
    text = json.dumps(report, indent=2, sort_keys=True)
    if args.out:
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    print(text)
    print("AUDIO_PROVENANCE:", "PASS" if report["ok"] else "FAIL",
          f"issues={len(report['issues'])}")
    return 0 if report["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
