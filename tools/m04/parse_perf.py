#!/usr/bin/env python3
"""Summarize the SSSVRecomp-NX performance windows from an nxlink stdout log.

The application prints one `[perf]` line and one `[r64]`/`[r64fb]` pair per
approximately one-second window. This tool joins them, attaches the most recent
guest state (from `[diag] host` and `TITLE_DIAG`), and prints either a markdown
table or CSV for a window selected by guest time.

It is a read-only analysis helper: it never touches the console and it never
writes into a run directory.

Usage:
    python tools/m04/parse_perf.py <log> --from-t 170000 --to-t 182000
    python tools/m04/parse_perf.py <log> --csv > windows.csv

Selection semantics: `--from-t/--to-t` match the last guest `t_ms` observed
before the window was printed, i.e. the state the window was measured in. A
window with no preceding `[diag]`/`TITLE_DIAG` line has `t_ms` = -1 and is
never selected by a time filter.
"""

import argparse
import re
import statistics
import sys
from pathlib import Path

KV = re.compile(r"([A-Za-z0-9_]+)=(-?\d+(?:\.\d+)?)")

# Columns printed in the markdown table, in order: (key, header).
TABLE_COLUMNS = [
    ("t_ms", "t_ms"),
    ("dl_n", "dl_n"),
    ("dl_ms", "dl_ms"),
    ("fs_ms", "fs_ms"),
    ("rs_n", "rs_n"),
    ("wait_ms", "wait_ms"),
    ("gpu_ms", "gpu_ms"),
    ("wl_gpu_ms", "wl_gpu"),
    ("wlr_n", "wlr"),
    ("wls_n", "wls"),
    ("idle_n", "idle"),
    ("prs_n", "prs"),
    ("prd_n", "prd"),
    ("scr_nz", "scr_nz"),
    ("dspec", "dspec"),
    ("dube", "dube"),
    ("level", "lvl"),
    ("m2d", "m2d"),
]

MEDIAN_KEYS = [
    "dl_ms",
    "fs_ms",
    "rs_ms",
    "wait_ms",
    "gpu_ms",
    "wl_gpu_ms",
    "wl_wall_ms",
    "prs_ms",
    "idle_ms",
    "scr_nz",
]


def parse_fields(line):
    return {key: (float(value) if "." in value else int(value)) for key, value in KV.findall(line)}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log", type=Path)
    parser.add_argument("--from-t", type=int, default=None, help="first guest t_ms to include")
    parser.add_argument("--to-t", type=int, default=None, help="last guest t_ms to include")
    parser.add_argument("--csv", action="store_true", help="print CSV instead of markdown")
    parser.add_argument("--all", action="store_true", help="include windows with t_ms = -1")
    args = parser.parse_args()

    windows = []
    current = None
    state = {"t_ms": -1, "level": -1, "m2d": -1, "intro": -1, "polls": -1}

    for line in args.log.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("[diag] host"):
            fields = parse_fields(line)
            if "t_ms" in fields:
                state["t_ms"] = int(fields["t_ms"])
            continue

        if line.startswith("TITLE_DIAG:"):
            fields = parse_fields(line)
            for key in ("level", "m2d", "intro", "polls"):
                if key in fields:
                    state[key] = int(fields[key])
            if "t_ms" in fields:
                state["t_ms"] = int(fields["t_ms"])
            continue

        if line.startswith("[perf]"):
            current = {"perf": parse_fields(line), "r64": {}, "r64fb": {}, "state": dict(state)}
            windows.append(current)
            continue

        if line.startswith("[r64]") and current is not None:
            current["r64"] = parse_fields(line)
            continue

        if line.startswith("[r64fb]") and current is not None:
            current["r64fb"] = parse_fields(line)
            continue

    selected = []
    for window in windows:
        t_ms = window["state"]["t_ms"]
        if t_ms < 0 and not args.all:
            continue
        if args.from_t is not None and (t_ms < 0 or t_ms < args.from_t):
            continue
        if args.to_t is not None and (t_ms < 0 or t_ms > args.to_t):
            continue
        selected.append(window)

    if not selected:
        print("no window matched the selection", file=sys.stderr)
        return 2

    def value(window, key):
        for source in ("r64fb", "r64", "perf", "state"):
            if key in window[source]:
                return window[source][key]
        return 0

    if args.csv:
        header = ["idx"] + [key for key, _ in TABLE_COLUMNS]
        print(",".join(header))
        for index, window in enumerate(selected):
            print(",".join([str(index)] + [str(value(window, key)) for key, _ in TABLE_COLUMNS]))
        return 0

    header = "| " + " | ".join(title for _, title in TABLE_COLUMNS) + " |"
    rule = "|" + "|".join("---" for _ in TABLE_COLUMNS) + "|"
    print(header)
    print(rule)
    for window in selected:
        cells = []
        for key, _ in TABLE_COLUMNS:
            raw = value(window, key)
            cells.append(f"{raw:.2f}" if isinstance(raw, float) else str(raw))
        print("| " + " | ".join(cells) + " |")

    print()
    print(f"windows={len(selected)}")
    for key in MEDIAN_KEYS:
        values = [value(window, key) for window in selected if value(window, key) > 0]
        if values:
            print(f"median {key}={statistics.median(values):.2f} n={len(values)}")

    for key in ("wlr_n", "wls_n", "idle_n", "prs_n", "prd_n", "rs_n", "dl_n", "sh_sub", "sh_new", "dspec", "dube"):
        total = sum(int(value(window, key)) for window in selected)
        print(f"sum {key}={total}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
