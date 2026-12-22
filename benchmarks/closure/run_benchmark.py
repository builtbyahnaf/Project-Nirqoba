#!/usr/bin/env python3
"""Build and run the V2 Micro-Phase 16 closure benchmark.

Measures the compile-time and invocation cost of closures that capture three
immutable values by value and one mutable value by cell, against a hand-written
baseline that passes the captured values explicitly. Both executables run the
same 200,000-iteration loop and must produce the same deterministic checksum.

Usage:
  python benchmarks/closure/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe] [--runs 7]
"""
from __future__ import annotations

import argparse
import json
import pathlib
import platform
import re
import statistics
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parent
PROJECT = ROOT.parents[1]
OUTPUT = ROOT / "build"
METRICS = ("capture_invocation_cycles",)
DETERMINISTIC_FIELDS = ("iterations", "closures")


def compiler_version():
    cmake = PROJECT / "CMakeLists.txt"
    try:
        text = cmake.read_text(encoding="utf-8")
    except OSError:
        return "unknown"
    match = re.search(r'NIRQOBA_VERSION_LABEL\s+"([^"]+)"', text)
    return match.group(1) if match else "unknown"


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
    median = int(statistics.median(samples))
    return {
        "median_cycles": median,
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

    closure_source = ROOT / "main.nrqba"
    baseline_source = ROOT / "baseline.nrqba"
    closure_exe = OUTPUT / "closure_benchmark.exe"
    baseline_exe = OUTPUT / "baseline_benchmark.exe"
    for path in (closure_exe, baseline_exe):
        try:
            path.unlink()
        except FileNotFoundError:
            pass

    # Warm both compiler invocations so measured samples do not pay for first
    # run file-cache or image-loader costs.
    compile_once(args.compiler, closure_source, closure_exe)
    compile_once(args.compiler, baseline_source, baseline_exe)

    closure_compile_samples = []
    baseline_compile_samples = []
    for run_index in range(args.runs):
        # Alternate order so one source is not always measured after the other.
        if run_index % 2 == 0:
            closure_compile_samples.append(
                compile_once(args.compiler, closure_source, closure_exe))
            baseline_compile_samples.append(
                compile_once(args.compiler, baseline_source, baseline_exe))
        else:
            baseline_compile_samples.append(
                compile_once(args.compiler, baseline_source, baseline_exe))
            closure_compile_samples.append(
                compile_once(args.compiler, closure_source, closure_exe))

    closure_runs = []
    baseline_runs = []
    for _ in range(args.runs):
        metrics = run_program(closure_exe)
        validate_metrics(metrics, "main.nrqba")
        closure_runs.append(metrics)
        baseline_metrics = run_program(baseline_exe)
        validate_metrics(baseline_metrics, "baseline.nrqba")
        baseline_runs.append(baseline_metrics)

    checksums = {run["checksum"] for run in closure_runs}
    if len(checksums) != 1:
        raise RuntimeError(f"nondeterministic checksum: {checksums}")
    checksum = closure_runs[0]["checksum"]
    baseline_checksums = {run["checksum"] for run in baseline_runs}
    if len(baseline_checksums) != 1:
        raise RuntimeError(
            f"nondeterministic baseline checksum: {baseline_checksums}")
    baseline_checksum = baseline_runs[0]["checksum"]
    if checksum != baseline_checksum:
        raise RuntimeError(
            "closure and baseline checksums differ: "
            f"{checksum} != {baseline_checksum}")
    for key in DETERMINISTIC_FIELDS:
        closure_values = {run[key] for run in closure_runs}
        baseline_values = {run[key] for run in baseline_runs}
        if len(closure_values) != 1 or len(baseline_values) != 1:
            raise RuntimeError(
                f"nondeterministic field {key}: {closure_values} / "
                f"{baseline_values}")
        if closure_runs[0][key] != baseline_runs[0][key]:
            raise RuntimeError(
                f"closure and baseline field {key} differ: "
                f"{closure_runs[0][key]} != {baseline_runs[0][key]}")

    closure_compile = summarize_ms(closure_compile_samples)
    baseline_compile = summarize_ms(baseline_compile_samples)
    delta_ms = round(
        closure_compile["median_ms"] - baseline_compile["median_ms"], 3)
    ratio = (
        round(closure_compile["median_ms"] / baseline_compile["median_ms"], 4)
        if baseline_compile["median_ms"] else None)

    closure_bytes = closure_exe.stat().st_size
    baseline_bytes = baseline_exe.stat().st_size
    size_ratio = (
        round(closure_bytes / baseline_bytes, 4) if baseline_bytes else None)

    first = closure_runs[0]
    invocation_count = first["iterations"] * first["closures"]
    closure_metric = summarize_cycles(
        [run[METRICS[0]] for run in closure_runs])
    baseline_metric = summarize_cycles(
        [run[METRICS[0]] for run in baseline_runs])
    report = {
        "compiler": args.compiler,
        "version": compiler_version(),
        "optimization": "-O2",
        "platform": platform.platform(),
        "timer": (
            "time.perf_counter() around each compiler invocation; "
            "time.cycles() around the runtime loop"),
        "runs": args.runs,
        "workload": {
            "immutable_value_captures": 3,
            "mutable_cell_captures": 1,
            "closures_per_iteration": first["closures"],
            "iterations": first["iterations"],
            "invocations_per_run": invocation_count,
            "compile_repetitions_per_source": args.runs,
            "runtime_runs": args.runs,
        },
        "compile_time": {
            "closure_main": closure_compile,
            "direct_baseline": baseline_compile,
            "delta_median_ms": delta_ms,
            "ratio": ratio,
        },
        "codegen": {
            "closure_executable_bytes": closure_bytes,
            "baseline_executable_bytes": baseline_bytes,
            "ratio": size_ratio,
        },
        "metrics": {METRICS[0]: closure_metric},
        "baseline_metrics": {METRICS[0]: baseline_metric},
        "cycles_per_invocation": {
            "closure_median": round(
                closure_metric["median_cycles"] / invocation_count, 4),
            "baseline_median": round(
                baseline_metric["median_cycles"] / invocation_count, 4),
        },
        "deterministic_output": {
            key: first[key] for key in DETERMINISTIC_FIELDS
        },
        "checksum": checksum,
        "baseline_checksum": baseline_checksum,
        "checksum_match": True,
    }
    pathlib.Path(args.out).write_text(
        json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
