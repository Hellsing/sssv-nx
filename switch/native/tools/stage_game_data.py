#!/usr/bin/env python3
"""Reproducible local extraction of the SSSV data segments (M04A N04).

The pinned mkst/sssv checkout carries the 637 ``src.us/data/*.c`` translation
units but not the ROM-derived ``src.us/data/inc/*.inc.c`` fragments they
include. Those are produced from the user's own US 1.0 ROM by splat, exactly as
the decomp's ``make extract`` does:

    python -m splat split sssv.us.yaml
    python tools/fixup_tlut.py
    python -m splat split sssv.us.yaml

This script performs the same three steps against a project-local venv (splat64
and spimdisasm pinned in the decomp's requirements.txt), verifies the ROM
identity first, and confirms the pinned checkout is left tracked-clean. It never
writes outside the out-of-tree checkout, and the ROM, .inc.c files and assets
stay gitignored there.

Usage:
    stage_game_data.py --python <venv>/Scripts/python.exe \
        --checkout <sssv-native>/sssv --rom <rom.z64>
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys

ROM_XXH3_64 = "912a068aadb0d0c5"
ROM_BYTES = 8388608


def die(msg: str) -> "NoReturn":
    print(f"stage_game_data: ERROR: {msg}", file=sys.stderr)
    raise SystemExit(1)


def run(argv: list[str], cwd: str) -> None:
    proc = subprocess.run(argv, cwd=cwd)
    if proc.returncode != 0:
        die(f"command failed ({proc.returncode}): {' '.join(argv)}")


def git_out(git: str, *args: str, cwd: str) -> str:
    proc = subprocess.run([git, *args], cwd=cwd, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE)
    if proc.returncode != 0:
        die(f"git {' '.join(args)} failed: "
            f"{proc.stderr.decode('utf-8', 'replace').strip()}")
    return proc.stdout.decode("utf-8", "replace").rstrip("\r\n")


def verify_rom(python: str, rom: str) -> str:
    if not os.path.isfile(rom):
        die(f"ROM not found: {rom}")
    size = os.path.getsize(rom)
    if size != ROM_BYTES:
        die(f"ROM size mismatch: {size} != {ROM_BYTES}")
    code = (
        "import sys,xxhash,pathlib;"
        "b=pathlib.Path(sys.argv[1]).read_bytes();"
        "print(xxhash.xxh3_64_hexdigest(b))"
    )
    proc = subprocess.run([python, "-c", code, rom], stdout=subprocess.PIPE)
    digest = proc.stdout.decode().strip()
    if digest != ROM_XXH3_64:
        die(f"ROM XXH3-64 mismatch: {digest} != {ROM_XXH3_64}")
    return digest


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--python", required=True, help="venv python with splat installed")
    ap.add_argument("--checkout", required=True, help="pinned mkst/sssv checkout")
    ap.add_argument("--rom", required=True, help="verified US 1.0 ROM")
    ap.add_argument("--git", default=shutil.which("git") or "git")
    args = ap.parse_args(argv)

    checkout = os.path.abspath(args.checkout)
    yaml = os.path.join(checkout, "sssv.us.yaml")
    if not os.path.isfile(yaml):
        die(f"not a mkst/sssv checkout: {checkout}")

    digest = verify_rom(args.python, os.path.abspath(args.rom))
    print(f"stage_game_data: ROM ok xxh3_64={digest} bytes={ROM_BYTES}")

    baserom = os.path.join(checkout, "baserom.us.z64")
    if not os.path.isfile(baserom) or os.path.getsize(baserom) != ROM_BYTES:
        shutil.copyfile(args.rom, baserom)
        print(f"stage_game_data: staged {baserom}")

    run([args.python, "-m", "splat", "split", "sssv.us.yaml"], checkout)
    run([args.python, "tools/fixup_tlut.py"], checkout)
    run([args.python, "-m", "splat", "split", "sssv.us.yaml"], checkout)

    inc_dir = os.path.join(checkout, "src.us", "data", "inc")
    inc = [n for n in os.listdir(inc_dir) if n.endswith(".inc.c")] if os.path.isdir(inc_dir) else []
    if not inc:
        die("extraction produced no .inc.c files")
    print(f"stage_game_data: {len(inc)} .inc.c fragments")

    dirty = git_out(args.git, "status", "--porcelain", "--untracked-files=no",
                    cwd=checkout)
    if dirty:
        die(f"pinned checkout is no longer tracked-clean:\n{dirty}")
    print("stage_game_data: pinned checkout tracked-clean")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
