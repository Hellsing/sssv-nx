#!/usr/bin/env python3
"""Generate the T05b RT64 platform patch from a working staged tree.

Usage:
    make_patches.py --rt64 <pinned lib/rt64> --staged out/rt64-frame/src \
        --out switch/experiments/rt64-frame/patches/0001-rt64-switch-platform.patch

Both trees are read as text and normalized to LF, so the patch applies to a
freshly staged (normalized) tree.
"""

import argparse
import difflib
import pathlib


def read(path: pathlib.Path) -> list[str]:
    return path.read_text(encoding="utf-8", errors="surrogateescape").replace("\r\n", "\n").splitlines(keepends=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--rt64", required=True, type=pathlib.Path)
    parser.add_argument("--staged", required=True, type=pathlib.Path)
    parser.add_argument("--out", required=True, type=pathlib.Path)
    args = parser.parse_args()

    original_root = args.rt64 / "src"
    staged_root = args.staged
    targets = [
        "common/rt64_thread.cpp",
        "contrib/plume/plume_vulkan.cpp",
        "contrib/plume/plume_vulkan.h",
        "gbi/rt64_gbi_f3d.cpp",
        "gbi/rt64_gbi_rdp.cpp",
        "hle/rt64_application.cpp",
        "hle/rt64_application_window.h",
        "hle/rt64_interpreter.cpp",
        "hle/rt64_present_queue.cpp",
        "hle/rt64_present_queue.h",
        "hle/rt64_rsp.cpp",
        "hle/rt64_state.cpp",
        "render/rt64_framebuffer_renderer.cpp",
        "render/rt64_raster_shader.cpp",
    ]

    chunks: list[str] = []
    changed = 0
    for relative in targets:
        before = read(original_root / relative)
        after = read(staged_root / relative)
        if before == after:
            continue
        diff = list(difflib.unified_diff(
            before, after,
            fromfile=f"a/{relative}", tofile=f"b/{relative}",
            n=4,
        ))
        if not diff:
            continue
        chunks.append(f"diff --git a/{relative} b/{relative}\n")
        chunks.extend(diff)
        if chunks and not chunks[-1].endswith("\n"):
            chunks.append("\n")
        changed += 1

    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text("".join(chunks), encoding="utf-8", newline="\n")
    print(f"make_patches: {changed} file(s) -> {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
