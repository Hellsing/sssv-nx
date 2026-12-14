#!/usr/bin/env python3
"""Stage the pinned libultraship-nx checkout with one checked-in LF patch.

The pinned checkout is never modified. A local disposable clone is created
under the build-owned staging directory, checked out at the exact pinned
commit with core.autocrlf=false (the source blobs are LF), and the checked-in
patch is applied and verified. CMake points its libultraship subdirectory at
the staged copy.

The patch has two parts: (1) it corrects libultraship's UAM rename pipeline
to include local COMDAT group signature symbols so UAM's private Mesa/nv50
definitions cannot collide with libEGL's COMDAT groups; (2) it adds
compile-time gated one-shot shader/prism/cache/UAM/DKSH/GPU trace markers
under SSSVNX_NATIVE_SHADER_TRACE, which only diagnostic builds define. The
trace portion is observation-only (no timeouts, SD writes or replacements);
production builds compile the markers out and use the pinned clean source.

Fail-closed rules:
  * the pinned checkout must be at the expected commit and tracked-clean;
  * the patch must be exactly the expected LF bytes and hash;
  * the staged tree must be at the exact pinned commit;
  * a clean staged tree is patched; an already-patched tree must pass the
    reverse check; any other dirty state is an error (no reset/checkout -f);
  * exactly the expected files must differ and all forward markers must exist.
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

PATCH_TARGETS = (
    "cmake/dependencies/switch.cmake",
    "src/fast/backends/gfx_deko3d.cpp",
)
EXPECTED_PATCHED_SHA256 = {
    "cmake/dependencies/switch.cmake":
        "675acbee7e283aaa67129498e869c844bfb24f11b030a2fdeac66675fa79897c",
    "src/fast/backends/gfx_deko3d.cpp":
        "69dc8c31ab9cb398fe26ebdaaae19deb4d79d4b4da5cfb652dbfa9ed33cead5e",
}
FWD_MARKERS = {
    "cmake/dependencies/switch.cmake": (
        "nm --defined-only ${CMAKE_BINARY_DIR}/uam/uam_all.o",
        r'$2 == \"n\"',
        "grep -v '^_ZN3uam'",
        "--redefine-syms=${CMAKE_BINARY_DIR}/uam/uam_rename.txt",
    ),
    "src/fast/backends/gfx_deko3d.cpp": (
        "SSSV_NATIVE_SHADER_TRACE",
        "worker_create_result",
        "program_create_enter",
        "prism_process_enter",
        "shader_cache_lookup_enter",
        "shader_job_queued",
        "uam_compile_enter",
        "shader_result_publish",
        "first_game_draw_enter",
    ),
}


class StageError(RuntimeError):
    pass


def die(msg: str) -> "NoReturn":
    print(f"stage_lus: ERROR: {msg}", file=sys.stderr)
    raise SystemExit(1)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: str | os.PathLike[str]) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def validate_stage_dir(stage: str) -> str:
    """Refuse destructive staging paths outside this repository's out/ tree."""
    repo_root = Path(__file__).resolve().parents[3]
    out_root = (repo_root / "out").resolve()
    resolved = Path(stage).resolve()
    if resolved == out_root or not resolved.is_relative_to(out_root):
        raise StageError(f"stage directory must be a child of {out_root}: {resolved}")
    return str(resolved)


def verify_patch_bytes(data: bytes, expected_sha256: str) -> str:
    if not isinstance(data, (bytes, bytearray)):
        raise StageError("patch data must be bytes")
    if b"\r" in data:
        raise StageError("patch contains CR bytes; the checked-in patch must be LF-only")
    digest = sha256_bytes(data)
    if not expected_sha256 or digest.lower() != expected_sha256.lower():
        raise StageError(
            f"patch SHA-256 mismatch: expected {expected_sha256}, actual {digest}"
        )
    return digest


def parse_patch_targets(text: str) -> tuple[str, ...]:
    targets: list[str] = []
    for line in text.splitlines():
        if line.startswith("+++ b/"):
            rel = line[len("+++ b/"):]
            if rel not in targets:
                targets.append(rel)
    return tuple(targets)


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
    return git(git_exe, *args, cwd=cwd).stdout.decode("utf-8", "replace").rstrip("\r\n")


def tracked_status(git_exe: str, repo: str) -> str:
    return git_out_raw(git_exe, "status", "--porcelain", "--untracked-files=no",
                       cwd=repo)


def verify_pin(git_exe: str, repo: str, expected: str, label: str,
               require_clean: bool = True) -> None:
    if not os.path.isdir(os.path.join(repo, ".git")):
        raise StageError(f"{label}: not a git checkout: {repo}")
    head = git_out(git_exe, "rev-parse", "HEAD", cwd=repo)
    if head != expected:
        raise StageError(
            f"{label}: revision mismatch\n  path:     {repo}\n"
            f"  expected: {expected}\n  actual:   {head}"
        )
    if require_clean:
        dirty = tracked_status(git_exe, repo)
        if dirty:
            raise StageError(
                f"{label}: tracked modifications in {repo}; refusing to build a "
                f"different revision than the pin:\n{dirty}"
            )


def patch_state(git_exe: str, repo: str, patch_path: str) -> str:
    fwd = git(git_exe, "apply", "--check", patch_path, cwd=repo, check=False)
    rev = git(git_exe, "apply", "--reverse", "--check", patch_path, cwd=repo,
              check=False)
    status = tracked_status(git_exe, repo)
    if rev.returncode == 0 and fwd.returncode != 0:
        return "applied"
    if fwd.returncode == 0 and rev.returncode != 0 and not status:
        return "clean"
    if not status and rev.returncode != 0 and fwd.returncode != 0:
        err = (fwd.stderr or b"").decode("utf-8", "replace").strip()
        raise StageError(
            f"patch applies in neither direction to a clean tree at {repo}:\n{err}"
        )
    return "dirty"


def verify_tree(git_exe: str, repo: str, patch_path: str) -> dict[str, str]:
    rev = git(git_exe, "apply", "--reverse", "--check", patch_path, cwd=repo,
              check=False)
    if rev.returncode != 0:
        raise StageError(
            "staged libultraship tree is not in the patched state (reverse check "
            "failed):\n" + (rev.stderr or b"").decode("utf-8", "replace")
        )
    status = tracked_status(git_exe, repo)
    changed = sorted(line[3:] for line in status.splitlines() if line.strip())
    if changed != sorted(PATCH_TARGETS):
        raise StageError(
            "staged libultraship tree does not modify exactly the expected files\n"
            f"  expected: {sorted(PATCH_TARGETS)}\n  actual:   {changed}"
        )
    for rel, markers in FWD_MARKERS.items():
        text = Path(repo, rel).read_text(encoding="utf-8", errors="replace")
        if "\r" in text:
            raise StageError(f"staged file has CR line endings: {rel}")
        for marker in markers:
            if marker not in text:
                raise StageError(f"marker missing after patch: {rel}: {marker!r}")
    files = {rel: sha256_file(Path(repo, rel)) for rel in PATCH_TARGETS}
    for rel, expected in EXPECTED_PATCHED_SHA256.items():
        if files.get(rel) != expected:
            raise StageError(
                f"patched file hash mismatch for {rel}: expected {expected}, "
                f"actual {files.get(rel)}"
            )
    return files


def clone_lus(git_exe: str, src: str, dst: str, pin: str) -> None:
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.isdir(dst):
        shutil.rmtree(dst)
    # --local hardlinks object files on the same volume: no network, no copy.
    run([git_exe, "-c", "core.autocrlf=false", "-c", "core.eol=lf",
         "clone", "--no-checkout", "--local", src, dst])
    git(git_exe, "config", "core.autocrlf", "false", cwd=dst)
    git(git_exe, "config", "core.eol", "lf", cwd=dst)
    git(git_exe, "checkout", "--detach", pin, cwd=dst)


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--git", required=True, help="git executable")
    ap.add_argument("--lus", required=True, help="pinned libultraship-nx checkout")
    ap.add_argument("--stage", required=True, help="build-owned staging directory")
    ap.add_argument("--lus-pin", required=True, help="expected libultraship commit")
    ap.add_argument("--patch", required=True, help="checked-in LF patch file")
    ap.add_argument("--expected-patch-sha256", required=True)
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args(argv)

    try:
        git_exe = os.path.abspath(args.git)
        lus_src = os.path.abspath(args.lus)
        stage = validate_stage_dir(args.stage)
        src = os.path.join(stage, "libultraship-src")
        patch_copy = os.path.join(stage, "patch", "lus-native-shader-trace.patch")
        manifest_path = os.path.join(stage, "manifest.json")

        os.makedirs(stage, exist_ok=True)
        verify_pin(git_exe, lus_src, args.lus_pin, "libultraship-nx")

        patch_data = Path(args.patch).read_bytes()
        digest = verify_patch_bytes(patch_data, args.expected_patch_sha256)
        targets = parse_patch_targets(patch_data.decode("utf-8"))
        if targets != PATCH_TARGETS:
            raise StageError(
                f"unexpected patch targets: expected {PATCH_TARGETS}, actual {targets}"
            )
        os.makedirs(os.path.dirname(patch_copy), exist_ok=True)
        Path(patch_copy).write_bytes(patch_data)
        if sha256_file(patch_copy) != digest:
            raise StageError("patch bytes changed while writing staged copy")

        if not os.path.isdir(os.path.join(src, ".git")):
            if os.path.isdir(src):
                shutil.rmtree(src)
            clone_lus(git_exe, lus_src, src, args.lus_pin)

        verify_pin(git_exe, src, args.lus_pin, "staged libultraship-nx",
                   require_clean=False)
        state = patch_state(git_exe, src, patch_copy)
        if state == "clean":
            git(git_exe, "apply", patch_copy, cwd=src)
            state = patch_state(git_exe, src, patch_copy)
            if state != "applied":
                raise StageError(f"patch did not reach applied state (got {state})")
            if not args.quiet:
                print(f"stage_lus: applied shader trace patch {digest}")
        elif state == "applied":
            if not args.quiet:
                print("stage_lus: staged tree already carries the shader trace patch")
        else:
            raise StageError(
                "staged libultraship tree is dirty and not in the expected patched "
                "state; delete the staging directory to rebuild it (never resetting "
                "a dirty tree)"
            )

        files = verify_tree(git_exe, src, patch_copy)
        manifest = {
            "libultraship_nx": {"path": lus_src, "head": args.lus_pin},
            "patch": {
                "source": os.path.abspath(args.patch),
                "path": patch_copy,
                "sha256": digest,
                "bytes": len(patch_data),
                "targets": list(PATCH_TARGETS),
            },
            "patched_files": files,
            "git": git_out(git_exe, "--version"),
        }
        Path(manifest_path).write_text(
            json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8"
        )
        if not args.quiet:
            print(f"stage_lus: manifest {manifest_path}")
            print(f"stage_lus: LUS_STAGED_SRC={src}")
        return 0
    except StageError as exc:
        die(str(exc))


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
