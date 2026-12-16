#!/usr/bin/env python3
"""Stage the pinned libultraship-nx checkout with checked-in LF patches.

The pinned checkout is never modified. A local disposable clone is created
under the build-owned staging directory, checked out at the exact pinned
commit with core.autocrlf=false (the source blobs are LF), and the checked-in
patches are applied and verified. CMake points its libultraship subdirectory at
the staged copy.

Two patches are kept separate:

* lus-native-uam-isolation.patch (always applied, production and diagnostic):
  fixes libultraship's UAM rename pipeline so the rename list covers the union
  of defined external symbols (including GNU unique symbols reported as
  lowercase ``u``) and all private COMDAT group signatures extracted from
  ``readelf --section-groups``, excluding the public ``uam::`` API. This keeps
  UAM's private Mesa/nv50 definitions and group signatures from merging with
  linked ``libEGL`` members.
* lus-native-shader-trace.patch (diagnostic only): adds compile-time-gated
  one-shot shader/prism/cache/UAM/DKSH/GPU stderr trace markers and a bounded
  first-overlay-2-job interpreter/backend step trace under
  ``SSSVNX_NATIVE_SHADER_TRACE``. The trace portion is observation-only (no
  timeouts, SD writes or replacements); production builds do not apply it and
  do not define the trace macro.

Fail-closed rules:
  * the pinned checkout must be at the expected commit and tracked-clean;
  * each patch must be exactly the expected LF bytes and hash;
  * the staged tree must be at the exact pinned commit;
  * a clean staged tree receives all requested patches; an already-patched
    tree must pass reverse checks, exact changed-file checks, marker checks
    and exact patched-file hashes; any other dirty state is an error (no
    reset/checkout -f);
  * isolation and trace patch targets must not overlap.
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

ISOLATION_PATCH_TARGETS = ("cmake/dependencies/switch.cmake",)
TRACE_PATCH_TARGETS = (
    "src/fast/backends/gfx_deko3d.cpp",
    "src/fast/backends/gfx_sdl2.cpp",
    "src/fast/interpreter.cpp",
)
PATCH_TARGETS = ISOLATION_PATCH_TARGETS + TRACE_PATCH_TARGETS

EXPECTED_PATCHED_SHA256 = {
    "cmake/dependencies/switch.cmake":
        "fe344bc169216758e78c05cd9ddcbe95748f45eaab3ec6a31a94c32abb8488d7",
    "src/fast/backends/gfx_deko3d.cpp":
        "a8a292a71e6b5cff9ae7b1b3642b791649458395726641fd08b32b72dfb332ec",
    "src/fast/interpreter.cpp":
        "6593fb52ed6d14b2b18102f17e63ee6ab11ce926a731e84a61ce7224e9e1e5fb",
    "src/fast/backends/gfx_sdl2.cpp":
        "e4dceaee90814edcb036460316d3cba9fb53dc4d1d43fc066b66dc2d7f3dd4ee",
}

ISOLATION_MARKERS = {
    "cmake/dependencies/switch.cmake": (
        "nm --defined-only ${CMAKE_BINARY_DIR}/uam/uam_all.o",
        r'$2 == \"u\"',
        r'$2 == \"n\"',
        "/^COMDAT group section/",
        "--section-groups",
        "grep -v '^_ZN3uam'",
        "sort -u",
        "--redefine-syms=${CMAKE_BINARY_DIR}/uam/uam_rename.txt",
    ),
}

TRACE_MARKERS = {
    "src/fast/backends/gfx_deko3d.cpp": (
        "SSSV_NATIVE_SHADER_TRACE",
        "worker_create_result",
        "worker_start_result",
        "worker_entry",
        "uam_init_return",
        "program_create_enter",
        "prism_process_enter",
        "shader_cache_lookup_enter",
        "shader_job_queued",
        "uam_compile_enter",
        "shader_result_publish",
        "first_game_draw_enter",
        "SSSV_NATIVE_DK_TRACE",
        "startframe_enter",
        "startframe_fence_wait_enter",
        "startframe_acquire_enter",
        "endframe_enter",
        "flushandwait_enter",
        "upload_texture_enter",
        "guard_tex_write_wait_enter",
        "draw_enter",
        "program_create_return",
        "SSSV_NATIVE_SNAP_STAGE",
        "sssv_native_diag_lus_stage",
    ),
    "src/fast/interpreter.cpp": (
        "SSSV_NATIVE_INTERP_TRACE",
        "SSSV_NATIVE_SNAP_STAGE",
        "sssv_native_diag_lus_stage",
        "run_enter",
        "run_startframe_enter",
        "run_loop_enter",
        "step n=",
        "vtx_enter",
        "tri1_enter",
        "tri1_shader_lookup",
        "tri1_shader_info",
        "import_enter",
        "import_ci8_loop_enter",
        "loadblock_enter",
        "loadtile_enter",
        "texrect_enter",
        "fillrect_enter",
        "moveword_numlight",
        "flush_enter",
    ),
    "src/fast/backends/gfx_sdl2.cpp": (
        "SSSV_NATIVE_SNAP_STAGE",
        "sssv_native_diag_lus_stage",
        "SyncFramerateWithTime",
        "HandleEvents",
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


def verify_tree(git_exe: str, repo: str, patches: list[dict]) -> dict[str, str]:
    for patch in patches:
        rev = git(git_exe, "apply", "--reverse", "--check", patch["staged_path"],
                  cwd=repo, check=False)
        if rev.returncode != 0:
            raise StageError(
                f"staged libultraship tree is not in the expected {patch['kind']} "
                "patch state (reverse check failed):\n"
                + (rev.stderr or b"").decode("utf-8", "replace")
            )
    status = tracked_status(git_exe, repo)
    changed = sorted(line[3:] for line in status.splitlines() if line.strip())
    expected = sorted(t for patch in patches for t in patch["targets"])
    if len(set(expected)) != len(expected):
        raise StageError(f"patch targets overlap: {expected}")
    if changed != expected:
        raise StageError(
            "staged libultraship tree does not modify exactly the expected files\n"
            f"  expected: {expected}\n  actual:   {changed}"
        )
    files: dict[str, str] = {}
    for patch in patches:
        for rel, markers in patch["markers"].items():
            text = Path(repo, rel).read_text(encoding="utf-8", errors="replace")
            if "\r" in text:
                raise StageError(f"staged file has CR line endings: {rel}")
            for marker in markers:
                if marker not in text:
                    raise StageError(f"marker missing after patch: {rel}: {marker!r}")
        for rel in patch["targets"]:
            files[rel] = sha256_file(Path(repo, rel))
    for rel, expected_hash in EXPECTED_PATCHED_SHA256.items():
        if rel in files and files[rel] != expected_hash:
            raise StageError(
                f"patched file hash mismatch for {rel}: expected {expected_hash}, "
                f"actual {files[rel]}"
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


def load_patch(kind: str, source: str, expected_sha256: str,
               expected_targets: tuple[str, ...],
               markers: dict[str, tuple[str, ...]]) -> dict:
    data = Path(source).read_bytes()
    digest = verify_patch_bytes(data, expected_sha256)
    targets = parse_patch_targets(data.decode("utf-8"))
    if targets != expected_targets:
        raise StageError(
            f"unexpected {kind} patch targets: expected {expected_targets}, actual {targets}"
        )
    if set(targets) - set(markers):
        raise StageError(f"missing marker table for {kind} patch targets")
    return {
        "kind": kind,
        "source": os.path.abspath(source),
        "data": data,
        "digest": digest,
        "targets": targets,
        "markers": markers,
    }


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--git", required=True, help="git executable")
    ap.add_argument("--lus", required=True, help="pinned libultraship-nx checkout")
    ap.add_argument("--stage", required=True, help="build-owned staging directory")
    ap.add_argument("--lus-pin", required=True, help="expected libultraship commit")
    ap.add_argument("--isolation-patch", required=True,
                    help="checked-in LF UAM-isolation patch (always applied)")
    ap.add_argument("--expected-isolation-sha256", required=True)
    ap.add_argument("--trace-patch", default="",
                    help="checked-in LF shader-trace patch (diagnostic only)")
    ap.add_argument("--expected-trace-sha256", default="")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args(argv)

    try:
        git_exe = os.path.abspath(args.git)
        lus_src = os.path.abspath(args.lus)
        stage = validate_stage_dir(args.stage)
        if bool(args.trace_patch) != bool(args.expected_trace_sha256):
            raise StageError(
                "--trace-patch and --expected-trace-sha256 must be provided together"
            )
        src = os.path.join(stage, "libultraship-src")
        patch_dir = os.path.join(stage, "patch")
        manifest_path = os.path.join(stage, "manifest.json")

        os.makedirs(stage, exist_ok=True)
        verify_pin(git_exe, lus_src, args.lus_pin, "libultraship-nx")

        patches = [
            load_patch("isolation", args.isolation_patch,
                       args.expected_isolation_sha256,
                       ISOLATION_PATCH_TARGETS, ISOLATION_MARKERS)
        ]
        if args.trace_patch:
            patches.append(
                load_patch("trace", args.trace_patch, args.expected_trace_sha256,
                           TRACE_PATCH_TARGETS, TRACE_MARKERS)
            )
        all_targets = sorted(t for p in patches for t in p["targets"])
        if len(set(all_targets)) != len(all_targets):
            raise StageError(f"isolation and trace patch targets overlap: {all_targets}")

        os.makedirs(patch_dir, exist_ok=True)
        for patch in patches:
            copy_path = os.path.join(patch_dir, os.path.basename(patch["source"]))
            Path(copy_path).write_bytes(patch["data"])
            if sha256_file(copy_path) != patch["digest"]:
                raise StageError(
                    f"patch bytes changed while writing staged copy: {copy_path}"
                )
            patch["staged_path"] = copy_path

        if not os.path.isdir(os.path.join(src, ".git")):
            if os.path.isdir(src):
                shutil.rmtree(src)
            clone_lus(git_exe, lus_src, src, args.lus_pin)

        verify_pin(git_exe, src, args.lus_pin, "staged libultraship-nx",
                   require_clean=False)
        profile = "diagnostic-trace" if len(patches) > 1 else "isolation"
        status = tracked_status(git_exe, src)
        if not status:
            for patch in patches:
                fwd = git(git_exe, "apply", "--check", patch["staged_path"],
                          cwd=src, check=False)
                if fwd.returncode != 0:
                    raise StageError(
                        f"{patch['kind']} patch does not apply to the clean staged "
                        "tree:\n" + (fwd.stderr or b"").decode("utf-8", "replace")
                    )
            for patch in patches:
                git(git_exe, "apply", patch["staged_path"], cwd=src)
            files = verify_tree(git_exe, src, patches)
            if not args.quiet:
                hashes = ", ".join(f"{p['kind']}={p['digest']}" for p in patches)
                print(f"stage_lus: applied {profile} patches {hashes}")
        else:
            try:
                files = verify_tree(git_exe, src, patches)
            except StageError as exc:
                raise StageError(
                    "staged libultraship tree is dirty and not in the expected "
                    "patched state; delete the staging directory to rebuild it "
                    f"(never resetting a dirty tree): {exc}"
                )
            if not args.quiet:
                print(f"stage_lus: staged tree already carries the {profile} patches")

        manifest = {
            "libultraship_nx": {"path": lus_src, "head": args.lus_pin},
            "profile": profile,
            "patches": [
                {
                    "kind": p["kind"],
                    "source": p["source"],
                    "path": p["staged_path"],
                    "sha256": p["digest"],
                    "bytes": len(p["data"]),
                    "targets": list(p["targets"]),
                }
                for p in patches
            ],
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
