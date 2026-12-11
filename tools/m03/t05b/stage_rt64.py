#!/usr/bin/env python3
"""Stage a patched copy of the pinned RT64 tree for the T05b Switch build.

The governance repo never edits the sibling upstream checkout. This script
copies <rt64>/src into a gitignored build directory, verifies the pinned
revision, and applies the project patch files in switch/experiments/rt64-frame/
patches in lexical order.

Usage:
    python tools/m03/t05b/stage_rt64.py \
        --rt64  <SSSV-upstream>/lib/rt64 \
        --out   out/rt64-frame/src \
        --patches switch/experiments/rt64-frame/patches

Exit code 0 on success. Re-running is safe: the output tree is recreated.
"""

import argparse
import hashlib
import json
import pathlib
import re
import shutil
import subprocess
import sys

PIN = "9166076c81de25c45b6f87eda32c83a4e627d0b2"


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def git_revision(path: pathlib.Path) -> str:
    result = subprocess.run(
        ["git", "-C", str(path), "rev-parse", "HEAD"],
        capture_output=True,
        text=True,
        check=False,
    )
    return result.stdout.strip()


def apply_unified_diff(root: pathlib.Path, patch: pathlib.Path) -> None:
    """Apply the project's own unified diffs without git.

    The staged tree lives inside the governance worktree, where `git apply`
    resolves paths against the repository root and silently skips them. This
    applier verifies every context line and fails closed.
    """
    lines = patch.read_text(encoding="utf-8").replace("\r\n", "\n").splitlines()
    index = 0
    while index < len(lines):
        if not lines[index].startswith("diff --git "):
            index += 1
            continue
        match = re.match(r"diff --git a/(.*) b/(.*)", lines[index])
        if match is None:
            raise RuntimeError(f"unparseable diff header in {patch.name}: {lines[index]}")
        relative = match.group(2)
        target = root / relative
        if not target.is_file():
            raise RuntimeError(f"patch target missing: {target}")
        index += 1
        while index < len(lines) and not lines[index].startswith("@@"):
            index += 1
        result = target.read_text(encoding="utf-8").replace("\r\n", "\n").splitlines(keepends=True)
        offset = 0
        while index < len(lines) and lines[index].startswith("@@"):
            header = re.match(r"@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@", lines[index])
            if header is None:
                raise RuntimeError(f"unparseable hunk header in {patch.name}: {lines[index]}")
            old_start = int(header.group(1))
            index += 1
            hunk: list[str] = []
            while index < len(lines) and lines[index][:1] in (" ", "+", "-"):
                hunk.append(lines[index])
                index += 1
            position = old_start - 1 + offset
            for hunk_line in hunk:
                tag = hunk_line[0]
                text = hunk_line[1:] + "\n"
                if tag == " ":
                    if position >= len(result) or result[position] != text:
                        raise RuntimeError(f"context mismatch in {relative} at line {position + 1}")
                    position += 1
                elif tag == "-":
                    if position >= len(result) or result[position] != text:
                        raise RuntimeError(f"removal mismatch in {relative} at line {position + 1}")
                    del result[position]
                    offset -= 1
                elif tag == "+":
                    result.insert(position, text)
                    position += 1
                    offset += 1
        target.write_text("".join(result), encoding="utf-8", newline="\n")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--rt64", required=True, type=pathlib.Path)
    parser.add_argument("--out", required=True, type=pathlib.Path)
    parser.add_argument("--patches", required=True, type=pathlib.Path)
    parser.add_argument("--interface", required=True, type=pathlib.Path)
    args = parser.parse_args()

    revision = git_revision(args.rt64)
    if revision != PIN:
        print(
            f"staging: pinned RT64 revision mismatch: {revision!r} != {PIN!r}",
            file=sys.stderr,
        )
        return 2

    source = args.rt64 / "src"
    if not (source / "hle" / "rt64_application.cpp").is_file():
        print(f"staging: not an RT64 tree: {source}", file=sys.stderr)
        return 2

    if args.out.exists():
        shutil.rmtree(args.out)
    args.out.parent.mkdir(parents=True, exist_ok=True)

    # Copy the translation-unit tree. The host DXC binaries are not needed for
    # the Switch target (the pinned SPIR-V headers are consumed directly) and
    # are several hundred megabytes, so they stay out of the staged tree.
    def ignore(directory: str, names: list[str]) -> set[str]:
        base = pathlib.Path(directory)
        skipped: set[str] = set()
        if base.name == "dxc" and base.parent.name == "contrib":
            skipped.update({"bin"})
        if base.name == "bin" and base.parent.name == "dxc":
            skipped.update(names)
        return skipped

    shutil.copytree(source, args.out, ignore=ignore)
    # RT64's C headers live at <rt64>/include, outside src/. Several units
    # include "../include/rt64_extended_gbi.h" relative to src/hle, so place it
    # at the matching relative location inside the staged root.
    shutil.copytree(args.rt64 / "include", args.out / "include")

    # The sibling checkout is CRLF on this host (git autocrlf). Normalize the
    # staged text files so the patch set and the compiler see one form.
    text_extensions = {".c", ".cc", ".cpp", ".h", ".hpp", ".inl", ".hlsl", ".hlsli", ".cmake", ".txt"}
    for path in args.out.rglob("*"):
        if path.is_file() and (path.suffix.lower() in text_extensions or path.name == "CMakeLists.txt"):
            data = path.read_bytes()
            if b"\r\n" in data:
                path.write_bytes(data.replace(b"\r\n", b"\n"))

    applied: list[dict[str, str]] = []
    for patch in sorted(args.patches.glob("*.patch")):
        try:
            apply_unified_diff(args.out, patch)
        except RuntimeError as error:
            print(f"staging: failed to apply {patch.name}: {error}", file=sys.stderr)
            return 3
        applied.append({"file": patch.name, "sha256": sha256(patch)})

    manifest = {
        "rt64_pin": PIN,
        "patches": applied,
    }

    # Compile the Vulkan backend from a directory that pairs it with the
    # vendored superset interface. Quoted includes resolve next to the source,
    # so the backend must physically sit beside the interface headers.
    backend_dir = args.out.parent / "backend"
    if backend_dir.exists():
        shutil.rmtree(backend_dir)
    backend_dir.mkdir(parents=True)
    plume_dir = args.out / "contrib" / "plume"
    for name in ("plume_vulkan.cpp", "plume_vulkan.h"):
        shutil.copy2(plume_dir / name, backend_dir / name)
    interface_hashes = {}
    for header in sorted(args.interface.glob("*.h")):
        shutil.copy2(header, backend_dir / header.name)
        interface_hashes[header.name] = sha256(header)
    manifest["interface"] = interface_hashes
    manifest["backend"] = {
        "plume_vulkan.cpp": sha256(backend_dir / "plume_vulkan.cpp"),
        "plume_vulkan.h": sha256(backend_dir / "plume_vulkan.h"),
    }

    (args.out / ".sssvnx-stage.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="ascii"
    )
    print(f"staging: {args.out} <- RT64 {PIN} with {len(applied)} patch(es)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
