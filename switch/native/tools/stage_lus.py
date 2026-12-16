#!/usr/bin/env python3
"""Stage the pinned libultraship-nx checkout with checked-in LF patches.

The pinned checkout is never modified. A local disposable clone is created
under the build-owned staging directory, checked out at the exact pinned
commit with core.autocrlf=false (the source blobs are LF), and the checked-in
patches are applied and verified. CMake points its libultraship subdirectory at
the staged copy.

Three patches are kept separate:

* lus-native-uam-isolation.patch (always applied, production and diagnostic):
  fixes libultraship's UAM rename pipeline so the rename list covers the union
  of defined external symbols (including GNU unique symbols reported as
  lowercase ``u``) and all private COMDAT group signatures extracted from
  ``readelf --section-groups``, excluding the public ``uam::`` API. This keeps
  UAM's private Mesa/nv50 definitions and group signatures from merging with
  linked ``libEGL`` members.
* lus-native-render-fix.patch (always applied, production and diagnostic):
  fixes the original RDP render-semantics defects in the Fast3D interpreter,
  shader templates and backends: 15-bit prim depth normalization by 32768 with
  flush-on-state-change, independent alpha computation vs GPU blending, and
  G_AC_THRESHOLD evaluated against the dynamic blend_color.a uniform for all
  four backends/templates. It also adds the pure-Fast include/fast/n64_rdp.h
  helper used by the host regression.
* lus-native-shader-trace.patch (diagnostic only): adds compile-time-gated
  one-shot shader/prism/cache/UAM/DKSH/GPU stderr trace markers and a bounded
  first-overlay-2-job interpreter/backend step trace under
  ``SSSVNX_NATIVE_SHADER_TRACE``. The trace portion is observation-only (no
  timeouts, SD writes or replacements); production builds do not apply it and
  do not define the trace macro. Its diff is based on the render-fix-patched
  files and is stacked after the render patch.

Fail-closed rules:
  * the pinned checkout must be at the expected commit and tracked-clean;
  * each patch must be exactly the expected LF bytes and hash;
  * the staged tree must be at the exact pinned commit;
  * a clean staged tree receives all requested patches in order (isolation,
    render, optional trace); CRLF bytes in a pinned patch target are normalized
    to LF in the disposable clone before applying, so every staged patched file
    is LF and deterministic;
  * an already-patched tree must pass exact changed-file checks, marker checks
    and exact profile-specific patched-file SHA-256 hashes; any other dirty
    state is an error (no reset/checkout -f);
  * isolation targets must not overlap render/trace targets, and the trace
    patch is stacked after render on its overlapping interpreter/backend files.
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
RENDER_PATCH_TARGETS = (
    "include/fast/backends/gfx_deko3d.h",
    "include/fast/backends/gfx_direct3d_common.h",
    "include/fast/backends/gfx_metal.h",
    "include/fast/backends/gfx_opengl.h",
    "include/fast/backends/gfx_rendering_api.h",
    "include/fast/interpreter.h",
    "include/fast/n64_rdp.h",
    "src/fast/backends/gfx_deko3d.cpp",
    "src/fast/backends/gfx_direct3d11.cpp",
    "src/fast/backends/gfx_metal.cpp",
    "src/fast/backends/gfx_opengl.cpp",
    "src/fast/interpreter.cpp",
    "src/fast/shaders/deko3d/default.shader.glsl",
    "src/fast/shaders/directx/default.shader.hlsl",
    "src/fast/shaders/metal/default.shader.metal",
    "src/fast/shaders/opengl/default.shader.glsl",
)
TRACE_PATCH_TARGETS = (
    "src/fast/backends/gfx_deko3d.cpp",
    "src/fast/backends/gfx_sdl2.cpp",
    "src/fast/interpreter.cpp",
)
PATCH_TARGETS = tuple(dict.fromkeys(
    ISOLATION_PATCH_TARGETS + RENDER_PATCH_TARGETS + TRACE_PATCH_TARGETS))

# Production profile: isolation + render patch (final LF bytes).
EXPECTED_PATCHED_SHA256 = {
    "cmake/dependencies/switch.cmake":
        "fe344bc169216758e78c05cd9ddcbe95748f45eaab3ec6a31a94c32abb8488d7",
    "include/fast/backends/gfx_deko3d.h":
        "d4ebc10d67a8d406bff7c7381865c142012d2a8772e3604118615aa5aa23dcd1",
    "include/fast/backends/gfx_direct3d_common.h":
        "4db177046eb90f04955a607aaa4925f1702f58c2d9bf870817687bbdc24ae992",
    "include/fast/backends/gfx_metal.h":
        "e0b43e5bf2bba9d01c238994e2738720d995a1fa7e3c400998072172e3f9b4cc",
    "include/fast/backends/gfx_opengl.h":
        "fbcaed9bb48da203f0456143c62be956cf3ebdd6cf03219840d0eb2f6ec4f3a7",
    "include/fast/backends/gfx_rendering_api.h":
        "d3f771ccdae8c3eb28da3289132d8881e0355a829fe7ec22090f26cb3b8e613d",
    "include/fast/interpreter.h":
        "8db9242da303b56b919a8473f55a96eb5083f7eea8b11778ef9ff3d5957e3368",
    "include/fast/n64_rdp.h":
        "ee386de5b2847c52aaa81a73f53e527372312e98a85fc5345273c7c0985897f2",
    "src/fast/backends/gfx_deko3d.cpp":
        "d07805d799dc9c9aef72e9ef5fd2882e4e3a5935d41309adb0fa6c6a0348a286",
    "src/fast/backends/gfx_direct3d11.cpp":
        "319a58f3976f0bd84fe8f984cc49ef5c598356a075b376483206975521d6475b",
    "src/fast/backends/gfx_metal.cpp":
        "0c835f541f826db19d6647673d081f000a8a3e1a296a65ca361ffcc09e190fad",
    "src/fast/backends/gfx_opengl.cpp":
        "d137ba06faa5e694da71598a9dc483d61fbf51dc23d4ebf47e8d8f460c9e5389",
    "src/fast/interpreter.cpp":
        "202e5b674585b7c039b6023273bc70ae29cfc25c834e54e33ff19805c201b609",
    "src/fast/shaders/deko3d/default.shader.glsl":
        "c6149b20992e63e72a999c7644c27b38af4e886854be6b4cfc841ef293a0c916",
    "src/fast/shaders/directx/default.shader.hlsl":
        "90aa6d0b4275523dfe6cbd50d35ca13fe7e406b5da04fda8f4b4fe6fb2095bcc",
    "src/fast/shaders/metal/default.shader.metal":
        "235951728ce86a11c78075d49bbe82d74de24bb510097154cc2c204785c74dda",
    "src/fast/shaders/opengl/default.shader.glsl":
        "85c276e0afb13966f3f270e6f93b99f75fb2adf112392817d20813f2813c933c",
}

# Diagnostic profile: isolation + render + stacked trace patch.
EXPECTED_DIAGNOSTIC_PATCHED_SHA256 = dict(EXPECTED_PATCHED_SHA256)
EXPECTED_DIAGNOSTIC_PATCHED_SHA256.update({
    "src/fast/backends/gfx_deko3d.cpp":
        "bcc960fd8832c14eb6e06f6578d1e511b3c78a707817946ae99214f951cc73a6",
    "src/fast/backends/gfx_sdl2.cpp":
        "e4dceaee90814edcb036460316d3cba9fb53dc4d1d43fc066b66dc2d7f3dd4ee",
    "src/fast/interpreter.cpp":
        "33950a163d1d1d77168e14c3d7a1a657a77db19c85c9caf4267943499e5d645b",
})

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

RENDER_MARKERS = {
    "include/fast/backends/gfx_deko3d.h": (
        "SetAlphaThreshold",
    ),
    "include/fast/backends/gfx_direct3d_common.h": (
        "SetAlphaThreshold",
        "alpha_threshold",
    ),
    "include/fast/backends/gfx_metal.h": (
        "SetAlphaThreshold",
        "alpha_threshold",
    ),
    "include/fast/backends/gfx_opengl.h": (
        "SetAlphaThreshold",
        "alpha_threshold_location",
    ),
    "include/fast/backends/gfx_rendering_api.h": (
        "SetAlphaThreshold",
        "mCurrentAlphaThreshold",
    ),
    "include/fast/interpreter.h": (
        "BLEND_ENABLE",
        "SHADER_ID_SHIFT = 18",
        "opt_blend",
    ),
    "include/fast/n64_rdp.h": (
        "N64_PRIM_DEPTH_SCALE = 32768.0f",
        "n64_prim_depth_to_clip",
        "n64_alpha_threshold_from_blend_color",
        "n64_derive_rdp_state",
    ),
    "src/fast/backends/gfx_deko3d.cpp": (
        "SetAlphaThreshold",
        "alphaThreshold",
    ),
    "src/fast/backends/gfx_direct3d11.cpp": (
        "SetAlphaThreshold",
        "opt_blend",
        "alpha_threshold",
    ),
    "src/fast/backends/gfx_metal.cpp": (
        "SetAlphaThreshold",
        "opt_blend",
        "alpha_threshold",
    ),
    "src/fast/backends/gfx_opengl.cpp": (
        "SetAlphaThreshold",
        "alpha_threshold_location",
    ),
    "src/fast/interpreter.cpp": (
        "n64_derive_rdp_state",
        "n64_prim_depth_to_clip",
        "n64_alpha_threshold_from_blend_color",
        "SetUseAlpha(flags.blend_enable)",
        "SHADER_OPT(BLEND_ENABLE)",
    ),
    "src/fast/shaders/deko3d/default.shader.glsl": (
        "float alpha_threshold;",
        "if (texel.a < alpha_threshold) discard;",
    ),
    "src/fast/shaders/directx/default.shader.hlsl": (
        "float alpha_threshold;",
        "if (texel.a < alpha_threshold) discard;",
    ),
    "src/fast/shaders/metal/default.shader.metal": (
        "float alpha_threshold;",
        "if (texel.w < drawUniforms.alpha_threshold) discard_fragment();",
    ),
    "src/fast/shaders/opengl/default.shader.glsl": (
        "uniform float alpha_threshold;",
        "if (texel.a < alpha_threshold) discard;",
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


def tracked_status_all(git_exe: str, repo: str) -> str:
    return git_out_raw(git_exe, "status", "--porcelain",
                       "--untracked-files=all", cwd=repo)


def normalize_patch_target_line_endings(repo: str, patches: list[dict]) -> None:
    """Normalize CRLF bytes in pinned patch targets in the disposable clone.

    The pinned libultraship-nx blob for the OpenGL shader template is CRLF
    even with core.autocrlf=false. Checked-in patches are LF-only and staged
    files are verified as LF; normalize only the targeted files before applying
    the patches (never the pinned checkout itself).
    """
    targets = sorted({target for patch in patches
                      for target in patch["targets"]})
    for rel in targets:
        path = Path(repo, rel)
        if not path.is_file():
            continue
        data = path.read_bytes()
        if b"\r" in data:
            path.write_bytes(data.replace(b"\r\n", b"\n").replace(b"\r", b"\n"))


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
    status = tracked_status_all(git_exe, repo)
    changed = sorted(line[3:] for line in status.splitlines() if line.strip())
    expected = sorted({t for patch in patches for t in patch["targets"]})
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
    diagnostic = any(patch["kind"] == "trace" for patch in patches)
    expected_hashes = (EXPECTED_DIAGNOSTIC_PATCHED_SHA256 if diagnostic
                       else EXPECTED_PATCHED_SHA256)
    for rel in expected:
        expected_hash = expected_hashes.get(rel)
        if expected_hash is None:
            raise StageError(f"no expected patched hash recorded for {rel}")
        if files[rel] != expected_hash:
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
    ap.add_argument("--render-patch", required=True,
                    help="checked-in LF render-semantics patch (always applied)")
    ap.add_argument("--expected-render-sha256", required=True)
    ap.add_argument("--trace-patch", default="",
                    help="checked-in LF shader-trace patch (diagnostic only, stacked on render)")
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
                       ISOLATION_PATCH_TARGETS, ISOLATION_MARKERS),
            load_patch("render", args.render_patch,
                       args.expected_render_sha256,
                       RENDER_PATCH_TARGETS, RENDER_MARKERS),
        ]
        if args.trace_patch:
            patches.append(
                load_patch("trace", args.trace_patch, args.expected_trace_sha256,
                           TRACE_PATCH_TARGETS, TRACE_MARKERS)
            )
        isolation_targets = set(patches[0]["targets"])
        stacked_targets = {t for p in patches[1:] for t in p["targets"]}
        if isolation_targets & stacked_targets:
            raise StageError(
                "isolation and render/trace patch targets overlap: "
                f"{sorted(isolation_targets & stacked_targets)}")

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
        profile = "diagnostic-trace" if any(
            p["kind"] == "trace" for p in patches) else "production"
        status = tracked_status(git_exe, src)
        if not status:
            normalize_patch_target_line_endings(src, patches)
            for patch in patches:
                fwd = git(git_exe, "apply", "--check", patch["staged_path"],
                          cwd=src, check=False)
                if fwd.returncode != 0:
                    raise StageError(
                        f"{patch['kind']} patch does not apply to the clean staged "
                        "tree:\n" + (fwd.stderr or b"").decode("utf-8", "replace")
                    )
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
