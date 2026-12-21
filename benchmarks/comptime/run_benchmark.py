#!/usr/bin/env python3
"""Build and run the V2 Micro-Phase 12 compile-time evaluation benchmark.

Measures the runtime cost of reading folded tables and the compile-time cost
of generating those tables, compared with an ordinary program that performs
the same runtime work from hard-coded tables.

Usage:
  python benchmarks/comptime/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe] [--runs 7]
"""
from __future__ import annotations

import argparse
import json
import pathlib
import platform
import statistics
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parent
PROJECT = ROOT.parents[1]
OUTPUT = ROOT / "build"
METRICS = ("folded_table_lookup_cycles",)
DETERMINISTIC_FIELDS = (
    "iterations",
    "table_size",
    "table_sum",
    "table_evens",
    "int_size",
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


def summarize_cycles(samples):
    return {
        "median_cycles": int(statistics.median(samples)),
        "min_cycles": min(samples),
        "max_cycles": max(samples),
        "samples": samples,
    }


def summarize_ms(samples):
    return {
        "median_ms": round(statistics.median(samples), 3),
        "min_ms": round(min(samples), 3),
        "max_ms": round(max(samples), 3),
        "samples_ms": [round(sample, 3) for sample in samples],
    }


def compile_once(compiler, source, executable):
    start = time.perf_counter()
    result = subprocess.run(
        [compiler, "build", str(source), "-O2", "-o", str(executable)],
        cwd=OUTPUT, capture_output=True, text=True)
    elapsed_ms = (time.perf_counter() - start) * 1000.0
    if result.returncode != 0:
        raise RuntimeError(
            f"compiler failed for {source.name} ({result.returncode}): "
            f"{result.stderr.strip() or result.stdout.strip()}")
    return elapsed_ms


def run_program(executable):
    result = subprocess.run(
        [str(executable)], cwd=PROJECT, capture_output=True, text=True)
    if result.returncode != 0:
        raise RuntimeError(
            f"{executable.name} failed ({result.returncode}): "
            f"{result.stderr.strip() or result.stdout.strip()}")
    return parse_metrics(result.stdout.splitlines())


def validate_metrics(metrics, label):
    for key in METRICS:
        if not isinstance(metrics.get(key), int):
            raise RuntimeError(f"{label}: missing metric {key!r}")
    for key in DETERMINISTIC_FIELDS + ("checksum",):
        if not isinstance(metrics.get(key), int):
            raise RuntimeError(f"{label}: missing field {key!r}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", default=str(
        PROJECT / "build/msvc-dev/bin/nirqoba.exe"))
    parser.add_argument("--runs", type=int, default=7)
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    args = parser.parse_args()
    if args.runs < 1:
        raise SystemExit("--runs must be at least 1")
    OUTPUT.mkdir(exist_ok=True)

    heavy_source = ROOT / "main.nrqba"
    baseline_source = ROOT / "baseline.nrqba"
    heavy_exe = OUTPUT / "comptime_benchmark.exe"
    baseline_exe = OUTPUT / "baseline_benchmark.exe"
    for path in (heavy_exe, baseline_exe):
        try:
            path.unlink()
        except FileNotFoundError:
            pass

    # Warm both compiler invocations so measured samples do not pay for first
    # run file-cache or image-loader costs.
    compile_once(args.compiler, heavy_source, heavy_exe)
    compile_once(args.compiler, baseline_source, baseline_exe)

    heavy_compile_samples = []
    baseline_compile_samples = []
    for run_index in range(args.runs):
        # Alternate order so one source is not always measured after the other.
        if run_index % 2 == 0:
            heavy_compile_samples.append(
                compile_once(args.compiler, heavy_source, heavy_exe))
            baseline_compile_samples.append(
                compile_once(args.compiler, baseline_source, baseline_exe))
        else:
            baseline_compile_samples.append(
                compile_once(args.compiler, baseline_source, baseline_exe))
            heavy_compile_samples.append(
                compile_once(args.compiler, heavy_source, heavy_exe))

    runs = []
    for _ in range(args.runs):
        metrics = run_program(heavy_exe)
        validate_metrics(metrics, "main.nrqba")
        runs.append(metrics)

    baseline_metrics = run_program(baseline_exe)
    validate_metrics(baseline_metrics, "baseline.nrqba")

    checksums = {run["checksum"] for run in runs}
    if len(checksums) != 1:
        raise RuntimeError(f"nondeterministic checksum: {checksums}")
    checksum = runs[0]["checksum"]
    if checksum != baseline_metrics["checksum"]:
        raise RuntimeError(
            "comptime and baseline checksums differ: "
            f"{checksum} != {baseline_metrics['checksum']}")
    for key in DETERMINISTIC_FIELDS:
        values = {run[key] for run in runs}
        if len(values) != 1:
            raise RuntimeError(f"nondeterministic field {key}: {values}")
        if runs[0][key] != baseline_metrics[key]:
            raise RuntimeError(
                f"comptime and baseline field {key} differ: "
                f"{runs[0][key]} != {baseline_metrics[key]}")

    heavy_compile = summarize_ms(heavy_compile_samples)
    baseline_compile = summarize_ms(baseline_compile_samples)
    delta_ms = round(
        heavy_compile["median_ms"] - baseline_compile["median_ms"], 3)
    ratio = (
        round(heavy_compile["median_ms"] / baseline_compile["median_ms"], 4)
        if baseline_compile["median_ms"] else None)

    first = runs[0]
    report = {
        "compiler": args.compiler,
        "version": "1.039-beta",
        "optimization": "-O2",
        "platform": platform.platform(),
        "timer": (
            "time.perf_counter() around each compiler invocation; "
            "time.cycles() around the runtime loop"),
        "runs": args.runs,
        "workload": {
            "iterations": first["iterations"],
            "table_size": first["table_size"],
            "generated_tables": 2,
            "compile_repetitions_per_source": args.runs,
            "runtime_runs": args.runs,
        },
        "compile_time": {
            "comptime_main": heavy_compile,
            "ordinary_baseline": baseline_compile,
            "delta_median_ms": delta_ms,
            "ratio": ratio,
        },
        "metrics": {
            key: summarize_cycles([run[key] for run in runs])
            for key in METRICS
        },
        "deterministic_output": {
            key: first[key] for key in DETERMINISTIC_FIELDS
        },
        "checksum": checksum,
        "baseline_checksum": baseline_metrics["checksum"],
        "checksum_match": True,
    }
    pathlib.Path(args.out).write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
