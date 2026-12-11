#!/usr/bin/env python3
"""Aggregate C3 hardware run logs into per-scenario/per-state statistics.

Reads `out/hil/runs/<run-id>/nxlink.stdout.log` plus `result.json`, extracts the
first creation of each uber state (the `C3_PIPELINE` lines without `sample=`),
the first-read output hashes, the cache extraction/load records, and writes a
JSON + Markdown summary under `out/analysis/`.

Usage:
  python tools/m03/t05/c3_aggregate.py c3a-20261211-1500 c3a-20261211-1515-2 ...
"""

from __future__ import annotations

import json
import re
import statistics
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
RUNS = ROOT / "out" / "hil" / "runs"
OUT = ROOT / "out" / "analysis"

PIPELINE_RE = re.compile(
    r"C3_PIPELINE scenario=(?P<scenario>\w+) state=(?P<state>\d+) "
    r"ms=(?P<ms>[0-9.]+) cache_hit=(?P<hit>[^ ]+)")
OUTPUT_RE = re.compile(
    r"C3_OUTPUT scenario=(?P<scenario>\w+) state=(?P<state>\d+) "
    r"sample=first sha256=(?P<sha>[0-9a-f]+) draw_cpu_ms=(?P<cpu>[0-9.]+) "
    r"gpu_ms=(?P<gpu>-?[0-9.]+)")
CACHE_GET_RE = re.compile(
    r"C3_CACHE_GET ms=(?P<ms>[0-9.]+) size=(?P<size>\d+) sha256=(?P<sha>[0-9a-f]+) "
    r"second_size=(?P<second>\d+)")


def load_run(run_id: str) -> dict | None:
    log = RUNS / run_id / "nxlink.stdout.log"
    if not log.is_file():
        return None
    text = log.read_text(errors="replace")
    result = {}
    rj = RUNS / run_id / "result.json"
    if rj.is_file():
        result = json.loads(rj.read_text())
    entry = {
        "run_id": run_id,
        "verdict": result.get("verdict"),
        "resultLine": result.get("resultLine"),
        "nroSha256": result.get("localSha256"),
        "pipeline": {},
        "outputs": {},
        "cacheGet": None,
        "cacheLoad": None,
        "appCacheHits": None,
    }
    for m in PIPELINE_RE.finditer(text):
        if "sample=" in text[m.start():text.find("\n", m.start())]:
            continue
        scenario = m.group("scenario")
        state = int(m.group("state"))
        entry["pipeline"].setdefault(scenario, {})[state] = {
            "ms": float(m.group("ms")),
            "hit": m.group("hit"),
        }
    for m in OUTPUT_RE.finditer(text):
        entry["outputs"].setdefault(m.group("scenario"), {})[int(m.group("state"))] = m.group("sha")
    m = CACHE_GET_RE.search(text)
    if m:
        entry["cacheGet"] = {
            "ms": float(m.group("ms")),
            "size": int(m.group("size")),
            "sha256": m.group("sha"),
            "secondSize": int(m.group("second")),
        }
    m = re.search(r"persisted cache loaded \((\d+) B", text)
    if m:
        entry["cacheLoad"] = {"size": int(m.group(1))}
    m = re.search(r"scenario D: cache_loaded=(\w+) app_cache_hits=(\d+)/(\d+)", text)
    if m:
        entry["appCacheHits"] = {
            "loaded": m.group(1),
            "hits": int(m.group(2)),
            "total": int(m.group(3)),
        }
    return entry


def main(argv: list[str]) -> int:
    runs = [load_run(r) for r in argv]
    runs = [r for r in runs if r is not None]
    if not runs:
        print("no run logs found", file=sys.stderr)
        return 1

    scenarios: dict[str, dict[int, list[float]]] = {}
    for run in runs:
        for scenario, states in run["pipeline"].items():
            for state, data in states.items():
                scenarios.setdefault(scenario, {}).setdefault(state, []).append(data["ms"])

    summary = {"runs": runs, "scenarios": {}}
    for scenario in sorted(scenarios):
        summary["scenarios"][scenario] = {}
        for state in sorted(scenarios[scenario]):
            values = scenarios[scenario][state]
            summary["scenarios"][scenario][state] = {
                "samples": len(values),
                "median_ms": round(statistics.median(values), 3),
                "min_ms": round(min(values), 3),
                "max_ms": round(max(values), 3),
                "values": [round(v, 3) for v in values],
            }

    # Cross-run output identity: every first-read hash for a scenario/state
    # must equal the first observed hash for that scenario/state.
    identity = {}
    for scenario in sorted({s for run in runs for s in run["outputs"]}):
        identity[scenario] = {}
        for state in range(8):
            hashes = {run["outputs"].get(scenario, {}).get(state) for run in runs}
            hashes.discard(None)
            identity[scenario][state] = len(hashes) == 1
    summary["output_identity"] = identity

    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "c3-summary.json").write_text(json.dumps(summary, indent=2) + "\n")

    lines = ["# C3 aggregate", ""]
    lines.append(f"Runs: {len(runs)}")
    for run in runs:
        lines.append(f"- `{run['run_id']}` verdict={run['verdict']} "
                     f"result={run['resultLine']} nro={run['nroSha256']}")
    lines.append("")
    lines.append("| Scenario | State | Samples | Median ms | Min ms | Max ms | Samples (ms) |")
    lines.append("|---|---:|---:|---:|---:|---:|---|")
    for scenario in sorted(scenarios):
        for state in sorted(scenarios[scenario]):
            d = summary["scenarios"][scenario][state]
            lines.append(
                f"| {scenario} | {state} | {d['samples']} | {d['median_ms']} | "
                f"{d['min_ms']} | {d['max_ms']} | {', '.join(str(v) for v in d['values'])} |")
    lines.append("")
    lines.append("Output identity (all runs for a scenario/state share one hash):")
    for scenario, states in summary["output_identity"].items():
        lines.append(f"- {scenario}: " + ", ".join(
            f"state{state}={'same' if ok else 'DIFF'}" for state, ok in states.items()))
    lines.append("")
    lines.append("Cache records:")
    for run in runs:
        cg = run["cacheGet"]
        if cg:
            lines.append(f"- `{run['run_id']}` get={cg['size']} B in {cg['ms']} ms "
                         f"sha={cg['sha256'][:16]} second={cg['secondSize']} B")
        if run["cacheLoad"]:
            lines.append(f"- `{run['run_id']}` load={run['cacheLoad']['size']} B")
        if run["appCacheHits"]:
            hits = run["appCacheHits"]
            lines.append(f"- `{run['run_id']}` app_cache_hits={hits['hits']}/{hits['total']}")
    (OUT / "c3-summary.md").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
