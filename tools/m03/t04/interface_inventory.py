#!/usr/bin/env python3
"""M03-T04: extract the plume interface surface from two header trees and diff it.

Reproducible measurement backing docs/m03/t04/interface-divergence.md.
No third-party deps. Read-only with respect to the input trees.

Usage:
  python interface_inventory.py --rt64 <dir> --sa2 <dir> [--json <out>]
"""
import argparse, json, re, sys
from pathlib import Path

HEADERS = [
    "plume_render_interface.h",
    "plume_render_interface_types.h",
    "plume_render_interface_builders.h",
]

# --- lexical helpers -------------------------------------------------------
RE_STRUCT   = re.compile(r'^\s*(?:struct|class)\s+(\w+)\s*(?::[^/{]*)?\{', re.M)
RE_ENUM     = re.compile(r'^\s*enum\s+class\s+(\w+)\s*(?::\s*[\w:]+)?\s*\{(.*?)\n\s*\};', re.M | re.S)
RE_VIRTUAL  = re.compile(r'^\s*virtual\s+(.+?)\b(\w+)\s*\((.*?)\)\s*(?:const\s*)?(?:override\s*)?(?:=\s*0\s*)?[;{]', re.M | re.S)
RE_TYPEDEF  = re.compile(r'^\s*typedef\s+(.+?);', re.M)


def strip_comments(text: str) -> str:
    """Remove // and /* */ comments but keep line structure for line numbers."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            while i < n and text[i] != '\n':
                i += 1
        elif c == '/' and i + 1 < n and text[i + 1] == '*':
            i += 2
            while i + 1 < n and not (text[i] == '*' and text[i + 1] == '/'):
                if text[i] == '\n':
                    out.append('\n')
                i += 1
            i += 2
        elif c == '"':
            out.append(c); i += 1
            while i < n and text[i] != '"':
                if text[i] == '\\':
                    out.append(text[i]); i += 1
                out.append(text[i]); i += 1
            if i < n:
                out.append(text[i]); i += 1
        else:
            out.append(c); i += 1
    return ''.join(out)


def norm_sig(s: str) -> str:
    """Normalise a signature for comparison: collapse whitespace, drop defaults."""
    s = re.sub(r'/\*.*?\*/', ' ', s, flags=re.S)
    s = re.sub(r'//[^\n]*', ' ', s)
    # drop default arguments: `= X` up to , or )
    s = re.sub(r'=\s*[^,)]+', '', s)
    s = re.sub(r'\s+', ' ', s).strip()
    s = s.replace(' *', '*').replace('* ', '*')
    s = s.replace(' &', '&').replace('& ', '&')
    return s


def parse_header(path: Path):
    raw = path.read_text(encoding='utf-8', errors='replace')
    text = strip_comments(raw)
    kinds, enums, virtuals, typedefs = {}, {}, {}, {}

    for m in RE_STRUCT.finditer(text):
        kinds[m.group(1)] = 'struct/class'

    for m in RE_ENUM.finditer(text):
        name, body = m.group(1), m.group(2)
        members = []
        for item in re.split(r',(?![^()]*\))', body):
            item = item.strip()
            if not item:
                continue
            k, _, v = item.partition('=')
            k = k.strip()
            if re.fullmatch(r'\w+', k or ''):
                members.append((k, v.strip()))
        enums[name] = members

    # virtuals: capture the enclosing struct by tracking braces is overkill here;
    # record the bare method name + normalised signature, which is what we diff on.
    for m in RE_VIRTUAL.finditer(text):
        ret, name, args = m.group(1), m.group(2), m.group(3)
        if name in ('if', 'for', 'while', 'switch', 'return'):
            continue
        sig = norm_sig(f'{ret} {name}({args})')
        # Key by name + arity so overloads are distinct entries and an *added*
        # overload is never misreported as a changed signature.
        arity = 0 if args.strip() in ('', 'void') else len(
            [x for x in re.split(r',(?![^()]*\))', args) if x.strip()])
        key = f'{name}/{arity}'
        virtuals[key] = sig

    for m in RE_TYPEDEF.finditer(text):
        typedefs[m.group(1).strip()] = True

    return {
        'raw_virtual_tokens': len(re.findall(r'\bvirtual\b', text)),
        'structs': sorted(kinds),
        'enums': {k: v for k, v in sorted(enums.items())},
        'virtuals': virtuals,
        'typedefs': sorted(typedefs),
    }


def flatten_enum_members(enums):
    out = {}
    for en, members in enums.items():
        for k, v in members:
            out[f'{en}::{k}'] = v
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--rt64', required=True)
    ap.add_argument('--sa2', required=True)
    ap.add_argument('--json')
    a = ap.parse_args()

    rt_dir, sa_dir = Path(a.rt64), Path(a.sa2)
    report = {'headers': {}, 'totals': {}}

    agg = {'rt64': {'structs': set(), 'virtuals': {}, 'enums': {}, 'typedefs': set()},
           'sa2':  {'structs': set(), 'virtuals': {}, 'enums': {}, 'typedefs': set()}}

    for h in HEADERS:
        rp, sp = rt_dir / h, sa_dir / h
        if not rp.exists() or not sp.exists():
            report['headers'][h] = {'error': 'missing file', 'rt64': rp.exists(), 'sa2': sp.exists()}
            continue
        r, s = parse_header(rp), parse_header(sp)
        report['headers'][h] = {
            'rt64_bytes': rp.stat().st_size, 'sa2_bytes': sp.stat().st_size,
            'rt64_structs': len(r['structs']), 'sa2_structs': len(s['structs']),
            'rt64_virtuals': len(r['virtuals']), 'sa2_virtuals': len(s['virtuals']),
            'rt64_enums': len(r['enums']), 'sa2_enums': len(s['enums']),
            'rt64_raw_virtual_tokens': r['raw_virtual_tokens'],
            'sa2_raw_virtual_tokens': s['raw_virtual_tokens'],
        }
        agg['rt64']['structs'].update(r['structs']);  agg['sa2']['structs'].update(s['structs'])
        agg['rt64']['virtuals'].update(r['virtuals']); agg['sa2']['virtuals'].update(s['virtuals'])
        agg['rt64']['enums'].update(r['enums']);       agg['sa2']['enums'].update(s['enums'])
        agg['rt64']['typedefs'].update(r['typedefs']); agg['sa2']['typedefs'].update(s['typedefs'])

    rt_m, sa_m = flatten_enum_members(agg['rt64']['enums']), flatten_enum_members(agg['sa2']['enums'])
    rt_v, sa_v = agg['rt64']['virtuals'], agg['sa2']['virtuals']

    only_rt64_v = sorted(set(rt_v) - set(sa_v))
    only_sa2_v  = sorted(set(sa_v) - set(rt_v))
    both_v      = sorted(set(rt_v) & set(sa_v))
    sig_changed = sorted(n for n in both_v if rt_v[n] != sa_v[n])
    enum_only_rt64 = sorted(set(rt_m) - set(sa_m))
    enum_only_sa2  = sorted(set(sa_m) - set(rt_m))
    struct_only_rt64 = sorted(agg['rt64']['structs'] - agg['sa2']['structs'])
    struct_only_sa2  = sorted(agg['sa2']['structs'] - agg['rt64']['structs'])

    report['diff'] = {
        'virtuals_only_in_rt64': only_rt64_v,
        'virtuals_only_in_sa2': only_sa2_v,
        'virtuals_in_both': len(both_v),
        'virtuals_signature_changed': {n: {'rt64': rt_v[n], 'sa2': sa_v[n]} for n in sig_changed},
        'enum_members_only_in_rt64': enum_only_rt64,
        'enum_members_only_in_sa2': enum_only_sa2,
        'structs_only_in_rt64': struct_only_rt64,
        'structs_only_in_sa2': struct_only_sa2,
    }
    report['totals'] = {
        'rt64_virtuals': len(rt_v), 'sa2_virtuals': len(sa_v),
        'rt64_enum_members': len(rt_m), 'sa2_enum_members': len(sa_m),
        'rt64_structs': len(agg['rt64']['structs']), 'sa2_structs': len(agg['sa2']['structs']),
        'shared_virtuals': len(both_v),
        'sa2_removes_virtuals': len(only_rt64_v),
        'sa2_adds_virtuals': len(only_sa2_v),
        'sa2_removes_enum_members': len(enum_only_rt64),
        'sa2_adds_enum_members': len(enum_only_sa2),
    }

    # Markdown summary
    print('# plume interface inventory (measured)\n')
    print('| Header | RT64 bytes | SA2 bytes | RT64 `virtual` decls | SA2 `virtual` decls |')
    print('|---|---:|---:|---:|---:|')
    for h, d in report['headers'].items():
        if 'error' in d:
            print(f'| {h} | - | - | - | - |'); continue
        print(f"| {h} | {d['rt64_bytes']} | {d['sa2_bytes']} | {d['rt64_raw_virtual_tokens']} | {d['sa2_raw_virtual_tokens']} |")
    t = report['totals']
    print('\n## Totals\n')
    for k, v in t.items():
        print(f'- `{k}` = **{v}**')
    print('\n## Virtuals only in RT64 (i.e. removed by SA2-NX)\n')
    print('\n'.join(f'- `{n}` — {rt_v[n]}' for n in only_rt64_v) or '_none_')
    print('\n## Virtuals only in SA2-NX (i.e. added)\n')
    print('\n'.join(f'- `{n}` — {sa_v[n]}' for n in only_sa2_v) or '_none_')
    print('\n## Shared virtuals whose signature changed\n')
    if sig_changed:
        for n in sig_changed:
            print(f'- `{n}`\n  - RT64: `{rt_v[n]}`\n  - SA2 : `{sa_v[n]}`')
    else:
        print('_none — every shared virtual has a byte-identical normalised signature_')
    print('\n## Enum members only in RT64\n')
    print('\n'.join(f'- `{n}`' for n in enum_only_rt64) or '_none_')
    print('\n## Enum members only in SA2-NX\n')
    print('\n'.join(f'- `{n}` = {sa_m[n] or "-"}' for n in enum_only_sa2) or '_none_')
    print('\n## Structs only in RT64 / only in SA2-NX\n')
    print(f'- only RT64: {struct_only_rt64 or "none"}')
    print(f'- only SA2 : {struct_only_sa2 or "none"}')

    if a.json:
        Path(a.json).write_text(json.dumps(report, indent=2), encoding='utf-8')
        print(f'\n[json] {a.json}', file=sys.stderr)


if __name__ == '__main__':
    main()


