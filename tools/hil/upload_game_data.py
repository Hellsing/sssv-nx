#!/usr/bin/env python3
"""Upload the locally verified SSSV ROM to the console's project game folder.

This is the scoped non-NRO data path authorised by the native tooling policy
(HIL file upload for verification/data, not the routine NRO deployment path).
It only accepts a `.z64` file inside the repository's ignored `rom/` folder and
the fixed project destination `/switch/sssvnx-game/rom.z64`, verifies the
console-side SHA-256 after the upload and never prints file contents.

Usage:
    python tools/hil/upload_game_data.py "rom/SpaceStation Silicon Valley (USA).z64"
"""

from __future__ import annotations

import argparse
import hashlib
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[1]
sys.path.insert(0, str(HERE))

import hil_switch as hil  # noqa: E402

REMOTE = "/switch/sssvnx-game/rom.z64"
EXPECTED_XXH3 = "912a068aadb0d0c5"
MAX_ROM_BYTES = 64 * 1024 * 1024


def xxh3_64(data: bytes) -> str | None:
    """Return the lowercase XXH3-64 hex digest using the pinned local xxhsum."""
    import shutil
    import subprocess
    import tempfile

    exe = shutil.which("xxhsum")
    candidates = [
        exe,
        r"C:\tools\sssv-m02\xxhsum\xxhsum.exe",
    ]
    for candidate in candidates:
        if not candidate or not Path(candidate).is_file():
            continue
        with tempfile.NamedTemporaryFile(delete=False) as handle:
            handle.write(data)
            temp_path = handle.name
        try:
            out = subprocess.run(
                [candidate, "-H3", temp_path],
                capture_output=True, text=True, timeout=120, check=False,
            )
        finally:
            Path(temp_path).unlink(missing_ok=True)
        text = out.stdout.strip().upper()
        marker = "XXH3_"
        index = text.find(marker)
        if index >= 0:
            digest = text[index + len(marker):].split()[0].lower()
            if len(digest) == 16:
                return digest
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("local", help="ROM under <repo>/rom ending in .z64")
    args = parser.parse_args()

    local = Path(args.local).resolve()
    rom_root = (REPO_ROOT / "rom").resolve()
    if not local.is_relative_to(rom_root):
        raise SystemExit("local ROM must stay inside the repository's rom/ folder")
    if local.suffix.lower() != ".z64":
        raise SystemExit("only .z64 files may be uploaded")
    if not local.is_file():
        raise SystemExit(f"local ROM missing: {local}")

    size = local.stat().st_size
    if size > MAX_ROM_BYTES:
        raise SystemExit(f"local ROM too large ({size} bytes)")

    data = local.read_bytes()
    sha256 = hashlib.sha256(data).hexdigest().upper()
    digest = xxh3_64(data)
    if digest != EXPECTED_XXH3:
        raise SystemExit(
            f"XXH3-64 mismatch: local={digest or 'unavailable'} expected={EXPECTED_XXH3}"
        )
    print(f"local={local.name} bytes={len(data)} sha256={sha256} xxh3={digest}")

    h = hil.SwitchClient(hil.load_config())
    with hil.device_lock("upload-game-data"):
        result = h.upload_file(local, REMOTE, sha256)
    print(
        f"remote={result['remote']} bytes={result['bytes']} "
        f"verified={result['verified']} sha256={result['sha256']}"
    )
    print(f"expected_xxh3={EXPECTED_XXH3} (validated by the console at startup)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
