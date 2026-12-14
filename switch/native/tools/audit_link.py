#!/usr/bin/env python3
"""Link-map guard for the SSSV native source route.

The production target must contain the original game C compiled from the
pinned mkst/sssv checkout and libultraship-nx's platform/renderer, and must not
contain any Recompile, RT64, plume, NVK or MIPS-libultra code.

This is a text check over the GNU ld map file; it is a posture check, not a
substitute for the runtime evidence the milestone requires.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

FORBIDDEN = (
    "recompiledfuncs",
    "recompiledpatches",
    "librecomp",
    "ultramodern",
    "n64modernruntime",
    "libultra_rom",
)

# Short names need boundaries. A bare substring match on "nvk" also matches
# deko3d's legitimate NvKind enum in dk::detail::MemBlock::getGpuAddrForImage, and
# a bare "rt64" matches any symbol ending in "port64". These patterns still catch
# the real artifacts (nvk_device.c, libnvk.so, /nvk/, librt64.a, rt64_*, plume_*).
FORBIDDEN_PATTERNS = (
    ("rt64", re.compile(r"librt64|(?<![a-z0-9])rt64(?![a-z0-9])")),
    ("plume", re.compile(r"(?<![a-z0-9])plume(?![a-z0-9])")),
    ("nvk", re.compile(r"libnvk|(?<![a-z0-9])nvk(?![a-z0-9])")),
)

# The pinned decomp ships its own libultra-era C library helpers in
# src.us/core/string.c with IDO signatures/return conventions (e.g. void
# strncpy(u8*, u8*, s16)).  If any of those strong symbols satisfy a
# newlib/libnx call site, the C ABI mismatch can corrupt runtime state before
# main (libnx argvSetup() relies on the standard char* strncpy return value).
# The game target therefore renames its copies (sssvnx_game_*) and this guard
# fails closed if any project archive supplies one of the C runtime symbols.
RUNTIME_PROVIDER_SYMBOLS = frozenset((
    "memset", "memcpy", "memmove", "memcmp", "bzero", "strlen", "strnlen",
    "strcmp", "strncmp", "strcpy", "strncpy", "strcat", "strncat",
    "strchr", "strrchr", "strstr", "strdup", "malloc", "calloc", "realloc",
    "free", "abort", "exit", "_exit", "atexit", "printf", "vprintf",
    "snprintf", "vsnprintf", "sprintf", "fprintf", "vfprintf", "fputs",
    "puts", "putchar", "getenv", "rand", "srand", "strtol", "strtoul",
    "atoi", "qsort",
))

ALLOWED_RUNTIME_PROVIDER_TOKENS = (
    "libc.a",
    "libg.a",
    "libsysbase.a",
    "libnx.a",
    "libgcc.a",
    "libstdc++.a",
    "libm.a",
)

# Match only the archive basename in an input-section path, never an arbitrary
# substring of a directory name (e.g. a project directory named libc.a.bak).
ALLOWED_RUNTIME_PROVIDER_RE = re.compile(
    r"(?:^|/)(?:" + "|".join(re.escape(token) for token in ALLOWED_RUNTIME_PROVIDER_TOKENS)
    + r")\("
)


def is_allowed_runtime_provider(provider: str) -> bool:
    normalized = provider.replace("\\", "/").lower()
    return ALLOWED_RUNTIME_PROVIDER_RE.search(normalized) is not None

REQUIRED = {
    "platform": (),
    "native-no-lus": (
        "libsssvnx_game.a",
        "thread6",
        "submit_graphics_task",
    ),
    "native": (
        "libsssvnx_game.a",
        "main_1050.c.obj",
        "thread6",
        "submit_graphics_task",
        "sssvnx_rom_segments",
        "sssvnx_game_assets",
        "libultraship",
        "fast3d",
        "deko3d",
    ),
}


def runtime_symbol_providers(text: str) -> dict[str, list[str]]:
    """Map critical C-runtime symbols to the object files GNU ld attributed.

    The map lists an input section line with its object path followed by one
    or more symbol lines carrying the same address.  We only need the final
    output-section attribution for the small critical-symbol set.
    """
    providers: dict[str, list[str]] = {}
    current_object: str | None = None
    section_re = re.compile(
        r"^\s*(?:\.[A-Za-z0-9_.$-]+\s+)?0x[0-9a-fA-F]+\s+0x[0-9a-fA-F]+\s+(.+)$"
    )
    symbol_re = re.compile(r"^\s*0x[0-9a-fA-F]+\s+([A-Za-z_][A-Za-z0-9_]*)\s*$")
    for line in text.splitlines():
        m = section_re.match(line)
        if m:
            tail = m.group(1).strip()
            if (".a(" in tail or ".o)" in tail or tail.endswith(".obj")
                    or tail.endswith(".o")):
                current_object = tail
            else:
                # Reset on any non-provider output-section/fill/linker-script
                # line so stale attribution cannot leak into later symbols.
                current_object = None
            continue
        m = symbol_re.match(line)
        if m and current_object:
            name = m.group(1)
            if name in RUNTIME_PROVIDER_SYMBOLS:
                providers.setdefault(name, [])
                if current_object not in providers[name]:
                    providers[name].append(current_object)
    return providers


def audit_map_text(text: str, phase: str, with_lus: str) -> tuple[int, list[str], list[str], list[str]]:
    key = phase if phase != "native" else ("native" if with_lus == "1" else "native-no-lus")
    # ld maps echo the host path separators; normalize before matching.
    lowered = text.replace("\\", "/").lower()
    violations = sorted({token for token in FORBIDDEN if token in lowered})
    violations += sorted({label for label, pattern in FORBIDDEN_PATTERNS if pattern.search(lowered)})
    missing = [token for token in REQUIRED[key] if token.lower() not in lowered]

    provider_lines: list[str] = []
    bad_providers: list[str] = []
    providers = runtime_symbol_providers(text)
    for symbol in sorted(providers):
        for provider in providers[symbol]:
            if not is_allowed_runtime_provider(provider):
                bad_providers.append(f"{symbol}={provider}")
                provider_lines.append(
                    f"AUDIT violation=runtime_provider symbol={symbol} provider={provider}")
    return (1 if (violations or missing or bad_providers) else 0,
            violations, missing, provider_lines)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--map", required=True, dest="map_path")
    parser.add_argument("--phase", choices=("platform", "native"), default="platform")
    parser.add_argument("--with-lus", choices=("0", "1"), default="1")
    args = parser.parse_args()
    key = args.phase if args.phase != "native" else ("native" if args.with_lus == "1" else "native-no-lus")

    map_path = pathlib.Path(args.map_path)
    if not map_path.is_file():
        print(f"AUDIT phase={args.phase} result=FAIL reason=missing-map path={map_path}")
        return 2

    text = map_path.read_text(encoding="utf-8", errors="replace")
    result, violations, missing, provider_lines = audit_map_text(
        text, args.phase, args.with_lus)

    if result:
        for token in violations:
            print(f"AUDIT violation=forbidden token={token}")
        for token in missing:
            print(f"AUDIT violation=missing token={token}")
        for line in provider_lines:
            print(line)
        count = len(violations) + len(missing) + len(provider_lines)
        print(f"AUDIT phase={key} result=FAIL violations={len(violations)} "
              f"missing={len(missing)} providers={len(provider_lines)}")
        return 1

    print(f"AUDIT phase={key} result=PASS map={map_path.name} bytes={len(text)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
