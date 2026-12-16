#!/usr/bin/env python3
"""Reference-hygiene check for the sssv-nx repository.

Scans tracked text files for retired project names, console paths and NRO names.
Active surfaces must use the current project name `sssv-nx`, the canonical game
folder `/switch/sssv-game/`, the output NRO `sssv-nx.nro`, and the canonical ROM
path `sdmc:/switch/sssv-game/rom.z64`.

Historical records, frozen legacy sources, legal patch notices and negative test
fixtures are explicit allowlisted exceptions. Active documentation links are
also checked for resolvable local targets.
"""

from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

FORBIDDEN = {
    "old_project_name": "SSSVRecomp-NX",
    "old_game_root": "/switch/sssvnx-game",
    "old_rom_or_asset_path": "sdmc:/switch/sssv/",
    "old_legacy_root": "/switch/SSSVRecomp",
    "old_nro_name": "sssvnx-native.nro",
}

# Historical evidence, frozen legacy/oracle trees and negative test fixtures are
# allowed to quote the old names/paths. Active files are not.
ALLOWED_PREFIXES = (
    "docs/PROGRESS.md",
    "docs/HANDOFF.md",
    "docs/milestones/",
    "docs/m04/",
    "docs/m04a/",
    "docs/m03/",
    "docs/m02/",
    "docs/adr/",
    "docs/renderer/",
    "docs/RISKS.md",
    "docs/MASTER_PLAN.md",
    "docs/baseline-desktop.md",
    "docs/HIL.md",  # active policy at top, dated session evidence below
    "switch/game/",
    "switch/experiments/",
    "tools/m03/",
    "switch/native/tests/",
    "tools/hygiene/check_references.py",
    "switch/native/tools/audit_artifact.py",  # contains the denylist itself
)
ALLOWED_TEST_FILES = (
    "tools/hil/test_recovery.py",
    "tools/hil/test_observe_production.py",
    "tools/hil/test_observe_trademark.py",
    "tools/hil/test_deployment_policy.py",
)
# The CLI self-check explicitly asserts that the retired game root is denied.
NEGATIVE_SELF_CHECK_FILES = ("tools/hil/switch_hil.py",)
# THIRD_PARTY_NOTICES may keep the former name only in dated legal notices and
# the historical-naming note; it must not carry old paths or the old NRO name.
THIRD_PARTY_NOTICES = "THIRD_PARTY_NOTICES.md"
THIRD_PARTY_ALLOWED = frozenset({"old_project_name"})

ACTIVE_LINK_DOCS = (
    "README.md",
    "docs/README.md",
    "docs/PROJECT.md",
)
LINK_RE = re.compile(r"\[[^\]]*\]\(([^)]+)\)")


def _allowed(relpath: str, key: str) -> bool:
    if relpath in ALLOWED_TEST_FILES:
        return True
    if relpath in NEGATIVE_SELF_CHECK_FILES:
        return key == "old_game_root"
    if relpath == THIRD_PARTY_NOTICES:
        return key in THIRD_PARTY_ALLOWED
    return any(relpath == p or relpath.startswith(p) for p in ALLOWED_PREFIXES)


def scan_text(relpath: str, text: str) -> list[dict]:
    violations: list[dict] = []
    for key, pattern in FORBIDDEN.items():
        if _allowed(relpath, key):
            continue
        for lineno, line in enumerate(text.splitlines(), start=1):
            if pattern in line:
                violations.append({
                    "path": relpath,
                    "line": lineno,
                    "key": key,
                    "pattern": pattern,
                    "text": line.strip()[:160],
                })
    return violations


def tracked_files(root: Path) -> list[str]:
    proc = subprocess.run(
        ["git", "-c", "core.quotepath=off", "ls-files", "-z"],
        cwd=root, capture_output=True, check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(proc.stderr.decode("utf-8", "replace").strip())
    return [p for p in proc.stdout.decode("utf-8", "replace").split("\0") if p]


def run(root: Path | None = None) -> list[dict]:
    root = Path(root or Path(__file__).resolve().parents[2])
    violations: list[dict] = []
    for relpath in tracked_files(root):
        path = root / relpath
        try:
            data = path.read_bytes()
        except OSError:
            continue
        if b"\0" in data[:8192]:
            continue
        violations.extend(scan_text(relpath, data.decode("utf-8", "replace")))
    return violations


def check_links(root: Path | None = None) -> list[dict]:
    root = Path(root or Path(__file__).resolve().parents[2])
    broken: list[dict] = []
    for doc in ACTIVE_LINK_DOCS:
        path = root / doc
        if not path.is_file():
            broken.append({"doc": doc, "link": "(missing document)"})
            continue
        text = path.read_text(encoding="utf-8")
        for raw in LINK_RE.findall(text):
            target = raw.strip().split()[0] if raw.strip() else ""
            if (not target or target.startswith(("#", "http://", "https://",
                                                 "mailto:"))):
                continue
            target = target.split("#", 1)[0]
            if not target:
                continue
            candidate = (path.parent / target).resolve()
            if not candidate.exists():
                broken.append({"doc": doc, "link": raw})
    return broken


def main(argv: list[str] | None = None) -> int:
    args = argv if argv is not None else sys.argv[1:]
    root = Path(args[0]).resolve() if args else None
    violations = run(root)
    broken = check_links(root)
    for v in violations:
        print(f"REFERENCE violation key={v['key']} path={v['path']}:{v['line']} "
              f"pattern={v['pattern']!r} line={v['text']!r}")
    for b in broken:
        print(f"LINK violation doc={b['doc']} target={b['link']!r}")
    if violations or broken:
        print(f"HYGIENE FAIL references={len(violations)} broken_links={len(broken)}")
        return 1
    print("HYGIENE PASS references=0 broken_links=0")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
