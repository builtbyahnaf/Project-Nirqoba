#!/usr/bin/env python3
"""Build and run the V2 Micro-Phase 10 source-aware readonly benchmark.

Usage:
  python benchmarks/readonly/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe] [--runs 7]
"""
from __future__ import annotations

import argparse
import json
import pathlib
import platform
import statistics
import subprocess

ROOT = pathlib.Path(__file__).resolve().parent
PROJECT = ROOT.parents[1]
OUTPUT = ROOT / "build"


def parse_metrics(lines):
    metrics = {}
    index = 0
    while index < len(lines):
        name = lines[index].strip()
        if not name:
            index += 1
            continue
        if name == "benchmark_done":
            break
        if index + 1 >= len(lines):
            raise RuntimeError(f"missing value for metric {name!r}")
        value_text = lines[index + 1].strip()
        try:
            value = int(value_text)
        except ValueError:
            value = value_text
        metrics[name] = value
        index += 2
    return metrics


def summarize(samples):
    return {
        "median_cycles": int(statistics.median(samples)),
        "min_cycles": min(samples),
        "max_cycles": max(samples),
        "samples": samples,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", default=str(
        PROJECT / "build/msvc-dev/bin/nirqoba.exe"))
    parser.add_argument("--runs", type=int, default=7)
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    args = parser.parse_args()
    OUTPUT.mkdir(exist_ok=True)

    source = ROOT / "main.nrqba"
    executable = OUTPUT / "readonly_benchmark.exe"
    subprocess.run(
        [args.compiler, "build", str(source), "-O2", "-o", str(executable)],
        cwd=OUTPUT, check=True, capture_output=True, text=True)

    runs = []
    for _ in range(args.runs):
        result = subprocess.run([str(executable)], cwd=PROJECT, check=True,
                                capture_output=True, text=True)
        metrics = parse_metrics(result.stdout.splitlines())
        for key in ("direct_read_cycles", "readonly_borrow_cycles",
                    "working_clean_read_cycles", "cow_commit_rounds_cycles"):
            if not isinstance(metrics.get(key), int):
                raise RuntimeError(f"missing metric {key!r}")
        if metrics.get("live_handles") != 0:
            raise RuntimeError("tracked working handles leaked")
        if metrics.get("live_owned_bytes") != 0:
            raise RuntimeError("tracked working private buffers leaked")
        if metrics.get("clean_peak_owned_bytes") != 0:
            raise RuntimeError("clean working value copied source bytes")
        if metrics.get("cow_peak_owned_bytes") != metrics.get("array_bytes"):
            raise RuntimeError("copy-on-write did not allocate exactly one array")
        if metrics.get("cow_committed") != metrics.get("cow_commit_rounds"):
            raise RuntimeError("unexpected commit conflict in timed rounds")
        runs.append(metrics)

    checksums = {run["checksum"] for run in runs}
    if len(checksums) != 1:
        raise RuntimeError(f"nondeterministic checksum: {checksums}")

    report = {
        "compiler": args.compiler,
        "version": "1.029-beta",
        "optimization": "-O2",
        "platform": platform.platform(),
        "timer": "time.cycles() around the language workload only",
        "runs": args.runs,
        "workload": {
            "reads_per_loop": 1000000,
            "array_elements": 256,
            "array_bytes": 2048,
            "cow_commit_rounds": 500,
        },
        "metrics": {},
    }
    for key in ("direct_read_cycles", "readonly_borrow_cycles",
                "working_clean_read_cycles", "cow_commit_rounds_cycles"):
        samples = [run[key] for run in runs]
        report["metrics"][key] = summarize(samples)
    direct = report["metrics"]["direct_read_cycles"]["median_cycles"]
    borrow = report["metrics"]["readonly_borrow_cycles"]["median_cycles"]
    clean = report["metrics"]["working_clean_read_cycles"]["median_cycles"]
    cow = report["metrics"]["cow_commit_rounds_cycles"]["median_cycles"]
    report["ratios"] = {
        "readonly_borrow_vs_direct": round(borrow / direct, 4)
            if direct else None,
        "working_clean_read_vs_direct": round(clean / direct, 4)
            if direct else None,
        "cow_cycles_per_round": round(cow / 500.0, 2),
    }
    report["memory"] = {
        "clean_peak_owned_bytes": runs[0]["clean_peak_owned_bytes"],
        "cow_peak_owned_bytes": runs[0]["cow_peak_owned_bytes"],
        "live_handles_after": runs[0]["live_handles"],
        "live_owned_bytes_after": runs[0]["live_owned_bytes"],
        "array_bytes": runs[0]["array_bytes"],
        "checksum": runs[0]["checksum"],
    }
    pathlib.Path(args.out).write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
