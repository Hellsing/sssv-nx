#!/usr/bin/env python3
"""M03-T04: measure which plume interface members are reachable from a source tree.

Answers "which parts of the interface are actually used", not "which parts exist".

Usage:
  python callsite_audit.py --interface <plume dir> --src <source root> [--json out]
"""
import argparse, json, re, sys
from pathlib import Path

HEADERS = ["plume_render_interface.h", "plume_render_interface_types.h"]
SRC_EXT = {".c", ".cc", ".cpp", ".cxx", ".h", ".hpp", ".hxx", ".inl"}

RE_VIRTUAL = re.compile(r'\bvirtual\s+(.+?)\b(\w+)\s*\((.*?)\)\s*(?:const\s*)?(?:override\s*)?(?:=\s*0\s*)?[;{]', re.S)
RE_ENUM = re.compile(r'enum\s+class\s+(\w+)\s*(?::\s*[\w:]+)?\s*\{(.*?)\n\s*\};', re.S)


def strip_comments(t):
    t = re.sub(r'/\*.*?\*/', ' ', t, flags=re.S)
    t = re.sub(r'//[^\n]*', ' ', t)
    return t


def collect_members(iface_dir: Path):
    virtuals, enums = {}, {}
    for h in HEADERS:
        p = iface_dir / h
        if not p.exists():
            continue
        t = strip_comments(p.read_text(encoding='utf-8', errors='replace'))
        for m in RE_VIRTUAL.finditer(t):
            virtuals[m.group(2)] = True
        for m in RE_ENUM.finditer(t):
            name, body = m.group(1), m.group(2)
            for item in re.split(r',(?![^()]*\))', body):
                k = item.strip().split('=')[0].strip()
                if re.fullmatch(r'\w+', k or ''):
                    enums.setdefault(name, set()).add(k)
    return virtuals, enums


def collect_sources(root: Path, excludes):
    """Walk the tree, skipping excluded path fragments.

    `contrib/` must be excluded when measuring RT64's *use* of the interface:
    it holds plank's vendored back ends (Vulkan/D3D12/Metal) plus the
    Vulkan-Headers submodule, none of which is compiled for Switch, and
    counting them would report the implementation as if it were a caller.
    """
    files = []
    for p in root.rglob('*'):
        if not p.is_file() or p.suffix.lower() not in SRC_EXT:
            continue
        rel = str(p).replace('\\', '/').lower()
        if any(x.lower() in rel for x in excludes):
            continue
        files.append(p)
    return files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--interface', required=True)
    ap.add_argument('--src', required=True)
    ap.add_argument('--label', default='src')
    ap.add_argument('--exclude', action='append', default=[],
                    help='path fragment to skip (repeatable), e.g. --exclude contrib')
    ap.add_argument('--json')
    a = ap.parse_args()

    virtuals, enums = collect_members(Path(a.interface))
    files = collect_sources(Path(a.src), a.exclude)

    # Concatenate the corpus once; measuring per-file counts is not needed.
    corpus_parts, per_file_hits = [], {}
    for f in files:
        try:
            txt = strip_comments(f.read_text(encoding='utf-8', errors='replace'))
        except OSError:
            continue
        corpus_parts.append(txt)
        per_file_hits[str(f)] = txt
    corpus = '\n'.join(corpus_parts)

    used_v, unused_v = [], []
    for name in sorted(virtuals):
        # a member is "reachable" if it is invoked or named anywhere in the tree
        n = len(re.findall(r'[\w\)\]]\s*(?:->|\.)\s*' + re.escape(name) + r'\s*\(', corpus))
        if n == 0:
            n = len(re.findall(r'\b' + re.escape(name) + r'\b', corpus))
        (used_v if n > 0 else unused_v).append((name, n))

    used_e, unused_e = [], []
    for en, members in sorted(enums.items()):
        for k in sorted(members):
            q = f'{en}::{k}'
            n = len(re.findall(re.escape(q), corpus))
            if n == 0:
                n = len(re.findall(r'\b' + re.escape(k) + r'\b', corpus))
            (used_e if n > 0 else unused_e).append((q, n))

    print(f'# Call-site reachability — {a.label}\n')
    print(f'- source files scanned: **{len(files)}**')
    print(f'- interface virtuals declared: **{len(virtuals)}**')
    print(f'- virtuals reachable: **{len(used_v)}** / unreachable: **{len(unused_v)}**')
    print(f'- enum members declared: **{sum(len(v) for v in enums.values())}**')
    print(f'- enum members reachable: **{len(used_e)}** / unreachable: **{len(unused_e)}**')
    print('\n## Unreachable virtuals\n')
    print('\n'.join(f'- `{n}`' for n, _ in unused_v) or '_none_')
    print('\n## Unreachable enum members\n')
    print('\n'.join(f'- `{e}`' for e, _ in unused_e) or '_none_')

    if a.json:
        Path(a.json).write_text(json.dumps({
            'files_scanned': len(files),
            'virtuals_declared': len(virtuals),
            'virtuals_used': [n for n, _ in used_v],
            'virtuals_unused': [n for n, _ in unused_v],
            'enum_used': [e for e, _ in used_e],
            'enum_unused': [e for e, _ in unused_e],
        }, indent=2), encoding='utf-8')
        print(f'\n[json] {a.json}', file=sys.stderr)


if __name__ == '__main__':
    main()

