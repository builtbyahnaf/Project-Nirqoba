#!/usr/bin/env python3
"""Build and run the V2 Micro-Phase 14 recursive-pattern benchmark.

Usage:
  python benchmarks/patterns/run_benchmark.py \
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
METRICS = (
    "switch_dense_cycles",
    "match_range_or_cycles",
    "match_nested_adt_cycles",
    "destructure_struct_cycles",
    "aggregate_match_cycles",
    "match_statement_cycles",
)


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
    executable = OUTPUT / "patterns_benchmark.exe"
    subprocess.run(
        [args.compiler, "build", str(source), "-O2", "-o", str(executable)],
        cwd=OUTPUT, check=True, capture_output=True, text=True)

    runs = []
    for _ in range(args.runs):
        result = subprocess.run([str(executable)], cwd=PROJECT, check=True,
                                capture_output=True, text=True)
        metrics = parse_metrics(result.stdout.splitlines())
        for key in METRICS:
            if not isinstance(metrics.get(key), int):
                raise RuntimeError(f"missing metric {key!r}")
        runs.append(metrics)

    checksums = {run["checksum"] for run in runs}
    if len(checksums) != 1:
        raise RuntimeError(f"nondeterministic checksum: {checksums}")

    first = runs[0]
    report = {
        "compiler": args.compiler,
        "version": "1.051-beta",
        "optimization": "-O2",
        "platform": platform.platform(),
        "timer": "time.cycles() around the language workload only",
        "runs": args.runs,
        "workload": {
            "iterations": first["iterations"],
            "nested_iterations": first["nested_iterations"],
            "dense_literals": 8,
            "range_modulus": 32,
        },
        "metrics": {},
    }
    for key in METRICS:
        report["metrics"][key] = summarize([run[key] for run in runs])
    iterations = report["workload"]["iterations"]
    nested_iterations = report["workload"]["nested_iterations"]
    dense = report["metrics"]["switch_dense_cycles"]["median_cycles"]
    range_cycles = report["metrics"]["match_range_or_cycles"]["median_cycles"]
    nested = report["metrics"]["match_nested_adt_cycles"]["median_cycles"]
    structure = report["metrics"]["destructure_struct_cycles"]["median_cycles"]
    aggregate = report["metrics"]["aggregate_match_cycles"]["median_cycles"]
    statement = report["metrics"]["match_statement_cycles"]["median_cycles"]
    dense_per_iteration = dense / iterations if iterations else 0
    report["cycles_per_iteration"] = {
        "switch_dense": round(dense_per_iteration, 4),
        "match_range_or": round(range_cycles / iterations, 4) if iterations else None,
        "match_nested_adt": round(nested / nested_iterations, 4)
        if nested_iterations else None,
        "destructure_struct": round(structure / iterations, 4) if iterations else None,
        "aggregate_match": round(aggregate / iterations, 4) if iterations else None,
        "match_statement": round(statement / iterations, 4) if iterations else None,
    }
    report["ratios"] = {
        "range_vs_dense": round(
            (range_cycles / iterations) / dense_per_iteration, 4)
            if dense_per_iteration and iterations else None,
        "nested_vs_dense": round(
            (nested / nested_iterations) / dense_per_iteration, 4)
            if dense_per_iteration and nested_iterations else None,
        "destructure_vs_dense": round(
            (structure / iterations) / dense_per_iteration, 4)
            if dense_per_iteration and iterations else None,
        "aggregate_vs_dense": round(
            (aggregate / iterations) / dense_per_iteration, 4)
            if dense_per_iteration and iterations else None,
        "statement_vs_dense": round(
            (statement / iterations) / dense_per_iteration, 4)
            if dense_per_iteration and iterations else None,
    }
    report["checksum"] = first["checksum"]
    pathlib.Path(args.out).write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
