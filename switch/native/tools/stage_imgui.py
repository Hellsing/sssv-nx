#!/usr/bin/env python3
"""Stage the pinned Dear ImGui source with libultraship's canonical patch.

Why this exists
---------------
libultraship-nx declares ImGui as a FetchContent dependency whose
``PATCH_COMMAND`` runs ``cmake/dependencies/git-patch.cmake`` on

    cmake/dependencies/patches/imgui-fixes-and-config.patch

That file is LF in the Git blob but CRLF in a Windows worktree whenever the
machine has ``core.autocrlf=true`` (the Git for Windows system default on this
host) and the repository has no ``.gitattributes`` pinning ``*.patch`` to LF.
libultraship-nx has no ``.gitattributes``. ``git apply`` matches context bytes
exactly, the CR is content, and the pinned ImGui tree is LF because ImGui's own
``.gitattributes`` declares ``* text=auto``. The patch therefore fails on all
four files, and ``git-patch.cmake`` first runs ``git reset --hard`` on the
reused checkout, destroying any prior state before failing again.

The repair below does not touch either pinned checkout and does not weaken the
patch. It reads the canonical bytes out of the *Git object database* (immune to
worktree EOL conversion), verifies the SHA-256 against the published value,
checks out ImGui at the exact pinned commit into a disposable build-owned
directory, applies the canonical patch explicitly, and verifies the resulting
tree. CMake is then pointed at that directory with
``FETCHCONTENT_SOURCE_DIR_IMGUI`` so libultraship never runs its own patch step.

Fail-closed rules
-----------------
* the libultraship checkout must be at the expected commit and tracked-clean;
* the extracted patch must hash to the expected SHA-256;
* the ImGui checkout must be at the expected commit and tracked-clean;
* a tree that is already patched is accepted only if the reverse check passes;
* a dirty staged tree that is not exactly the expected patched state is an
  error, never a reset -- this script never runs ``git reset``/``checkout -f``
  on a dirty tree.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

PATCH_REL = "cmake/dependencies/patches/imgui-fixes-and-config.patch"
PATCH_SHA256 = "dbfc9d146c849a594c444bc4244f23dd631806bcc2ab79762aa8631e7458bfa8"
IMGUI_COMMIT = "4806a1924ff6181180bf5e4b8b79ab4394118875"
IMGUI_TAG = "v1.91.9b-docking"
IMGUI_URL = "https://github.com/ocornut/imgui.git"

# Files the canonical patch touches, and a marker that must be present after it
# has been applied. Markers are asserted on decoded text; see verify_tree().
PATCH_TARGETS = (
    "backends/imgui_impl_metal.mm",
    "docs/CHANGELOG.txt",
    "backends/imgui_impl_sdl2.cpp",
    "imconfig.h",
)
FWD_MARKERS = {
    "imconfig.h": ("#define IMGUI_DEFINE_MATH_OPERATORS", "#define ImTextureID void*"),
}
ABSENT_MARKERS = {
    "backends/imgui_impl_metal.mm": "2025-01-08: Metal: Fixed memory leaks",
    "docs/CHANGELOG.txt": "Backends: Metal: Fixed leaks when using metal-cpp",
    "backends/imgui_impl_sdl2.cpp": "// FIXME: Technically feeding gamepad shouldn't depend on this now",
}


def die(msg: str) -> "NoReturn":
    print(f"stage_imgui: ERROR: {msg}", file=sys.stderr)
    raise SystemExit(1)


def run(argv: list[str], *, cwd: str | None = None, check: bool = True,
        capture: bool = True) -> subprocess.CompletedProcess:
    proc = subprocess.run(
        argv,
        cwd=cwd,
        stdout=subprocess.PIPE if capture else None,
        stderr=subprocess.PIPE if capture else None,
    )
    if check and proc.returncode != 0:
        err = (proc.stderr or b"").decode("utf-8", "replace").strip()
        die(f"command failed ({proc.returncode}): {' '.join(argv)}\n{err}")
    return proc


def git(git_exe: str, *args: str, cwd: str | None = None,
        check: bool = True) -> subprocess.CompletedProcess:
    return run([git_exe, *args], cwd=cwd, check=check)


def git_out(git_exe: str, *args: str, cwd: str | None = None) -> str:
    return git(git_exe, *args, cwd=cwd).stdout.decode("utf-8", "replace").strip()


def git_out_raw(git_exe: str, *args: str, cwd: str | None = None) -> str:
    """Like git_out but preserves meaningful leading whitespace.

    ``git status --porcelain`` uses the first column for the index status, so a
    leading space is significant. Stripping it shifts every path one byte left.
    """
    return git(git_exe, *args, cwd=cwd).stdout.decode("utf-8", "replace").rstrip("\r\n")


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def tracked_status(git_exe: str, repo: str) -> str:
    return git_out_raw(git_exe, "status", "--porcelain", "--untracked-files=no",
                       cwd=repo)


def verify_pin(git_exe: str, repo: str, expected: str, label: str,
               require_clean: bool = True) -> None:
    if not os.path.isdir(os.path.join(repo, ".git")):
        die(f"{label}: not a git checkout: {repo}")
    head = git_out(git_exe, "rev-parse", "HEAD", cwd=repo)
    if head != expected:
        die(f"{label}: revision mismatch\n  path:     {repo}\n"
            f"  expected: {expected}\n  actual:   {head}")
    if not require_clean:
        return
    dirty = tracked_status(git_exe, repo)
    if dirty:
        die(f"{label}: tracked modifications in {repo}; refusing to build a "
            f"different revision than the pin:\n{dirty}")


def extract_canonical_patch(git_exe: str, lus_src: str, out_path: str) -> str:
    """Write the patch blob to disk byte-for-byte and verify its SHA-256."""
    data = git(git_exe, "cat-file", "blob", f"HEAD:{PATCH_REL}", cwd=lus_src).stdout
    digest = sha256_bytes(data)
    if digest != PATCH_SHA256:
        die(f"canonical patch hash mismatch\n  expected: {PATCH_SHA256}\n"
            f"  actual:   {digest}\n  bytes:    {len(data)}")
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    with open(out_path, "wb") as fh:
        fh.write(data)
    if sha256_file(out_path) != PATCH_SHA256:
        die(f"patch bytes changed while writing {out_path}")
    return digest


def patch_state(git_exe: str, imgui: str, patch_path: str) -> str:
    """Return 'applied', 'clean' or 'dirty'."""
    fwd = git(git_exe, "apply", "--check", patch_path, cwd=imgui, check=False)
    rev = git(git_exe, "apply", "--reverse", "--check", patch_path, cwd=imgui,
              check=False)
    status = tracked_status(git_exe, imgui)
    if rev.returncode == 0 and fwd.returncode != 0:
        return "applied"
    if fwd.returncode == 0 and rev.returncode != 0 and not status:
        return "clean"
    if not status and rev.returncode != 0 and fwd.returncode != 0:
        # Neither direction applies but the tree is clean: not the pinned tag.
        err = (fwd.stderr or b"").decode("utf-8", "replace").strip()
        die(f"patch applies in neither direction to a clean ImGui tree at "
            f"{imgui}:\n{err}")
    return "dirty"


def verify_tree(git_exe: str, imgui: str, patch_path: str) -> dict:
    rev = git(git_exe, "apply", "--reverse", "--check", patch_path, cwd=imgui,
              check=False)
    if rev.returncode != 0:
        die("staged ImGui tree is not in the patched state (reverse check "
            "failed):\n" + (rev.stderr or b"").decode("utf-8", "replace"))
    status = tracked_status(git_exe, imgui)
    changed = sorted(line[3:] for line in status.splitlines() if line.strip())
    if changed != sorted(PATCH_TARGETS):
        die("staged ImGui tree does not modify exactly the expected files\n"
            f"  expected: {sorted(PATCH_TARGETS)}\n  actual:   {changed}")
    for rel, markers in FWD_MARKERS.items():
        text = open(os.path.join(imgui, rel), "r", encoding="utf-8",
                    errors="replace").read()
        for marker in markers:
            if marker not in text:
                die(f"marker missing after patch: {rel}: {marker!r}")
    for rel, marker in ABSENT_MARKERS.items():
        text = open(os.path.join(imgui, rel), "r", encoding="utf-8",
                    errors="replace").read()
        if marker in text:
            die(f"removed marker still present after patch: {rel}: {marker!r}")
    return {rel: sha256_file(os.path.join(imgui, rel)) for rel in PATCH_TARGETS}


def clone_imgui(git_exe: str, src: str, seed: str | None) -> None:
    os.makedirs(os.path.dirname(src), exist_ok=True)
    if seed:
        seed_head = git(git_exe, "rev-parse", "HEAD", cwd=seed, check=False)
        if seed_head.returncode == 0:
            # --local hardlinks objects on the same volume: no network, no copy.
            clone = git(git_exe, "clone", "--no-checkout", "--local", seed, src,
                        check=False)
            if clone.returncode == 0:
                print(f"stage_imgui: seeded ImGui clone from {seed}")
                git(git_exe, "checkout", "--detach", IMGUI_COMMIT, cwd=src)
                return
            shutil.rmtree(src, ignore_errors=True)
    print(f"stage_imgui: cloning ImGui {IMGUI_TAG} from {IMGUI_URL}")
    git(git_exe, "clone", "--no-checkout", "--depth", "1", "--branch", IMGUI_TAG,
        IMGUI_URL, src)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--git", required=True, help="git executable")
    ap.add_argument("--lus", required=True, help="pinned libultraship-nx checkout")
    ap.add_argument("--stage", required=True, help="build-owned staging directory")
    ap.add_argument("--lus-pin", default="90af8e5d52e0999048d5a24256c2d242e5a3a4bc")
    ap.add_argument("--seed", default=None,
                    help="optional existing ImGui clone to hardlink from")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args(argv)

    git_exe = os.path.abspath(args.git)
    lus_src = os.path.abspath(args.lus)
    stage = os.path.abspath(args.stage)
    out_root = (Path(__file__).resolve().parents[3] / "out").resolve()
    stage_resolved = Path(stage).resolve()
    if stage_resolved == out_root or not stage_resolved.is_relative_to(out_root):
        die(f"stage directory must be a child of {out_root} (got {stage_resolved}); "
            "refusing destructive staging outside out/")
    stage = str(stage_resolved)
    imgui = os.path.join(stage, "imgui-src")
    patch_path = os.path.join(stage, "patch", "imgui-fixes-and-config.patch")
    manifest_path = os.path.join(stage, "manifest.json")

    os.makedirs(stage, exist_ok=True)

    verify_pin(git_exe, lus_src, args.lus_pin, "libultraship-nx")
    digest = extract_canonical_patch(git_exe, lus_src, patch_path)

    if not os.path.isdir(os.path.join(imgui, ".git")):
        if os.path.isdir(imgui):
            shutil.rmtree(imgui)
        clone_imgui(git_exe, imgui, os.path.abspath(args.seed) if args.seed else None)

    verify_pin(git_exe, imgui, IMGUI_COMMIT, "ImGui", require_clean=False)

    state = patch_state(git_exe, imgui, patch_path)
    if state == "clean":
        git(git_exe, "apply", patch_path, cwd=imgui)
        state = patch_state(git_exe, imgui, patch_path)
        if state != "applied":
            die(f"patch did not reach the applied state (got {state})")
        print(f"stage_imgui: applied canonical patch {digest}")
    elif state == "applied":
        print("stage_imgui: staged tree already carries the canonical patch")
    else:
        die("staged ImGui tree is dirty and not in the canonical patched state; "
            "delete the staging directory to rebuild it (this script never "
            "resets a dirty tree)")

    files = verify_tree(git_exe, imgui, patch_path)
    manifest = {
        "libultraship_nx": {"path": lus_src, "head": args.lus_pin},
        "imgui": {"path": imgui, "head": IMGUI_COMMIT, "tag": IMGUI_TAG},
        "patch": {
            "path": patch_path,
            "source": f"{args.lus_pin}:{PATCH_REL}",
            "sha256": digest,
            "bytes": os.path.getsize(patch_path),
        },
        "patched_files": files,
        "git": git_out(git_exe, "--version"),
    }
    with open(manifest_path, "w", encoding="utf-8") as fh:
        json.dump(manifest, fh, indent=2, sort_keys=True)
        fh.write("\n")

    if not args.quiet:
        print(f"stage_imgui: manifest {manifest_path}")
        print(f"stage_imgui: IMGUI_SOURCE_DIR={imgui}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
