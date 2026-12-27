#!/usr/bin/env python3
"""Reproducible NVE Phase 7 runtime-enforcement benchmark (1.185-beta).

Measures three paths separately under -O2:
  1. unverified       - no verify clause, no runtime guard
  2. statically proven - runtime/hybrid clauses proven at compile time; guard eliminated
  3. dynamically guarded - runtime/hybrid clauses unresolved statically; guard emitted

For each program the script records:
  - optimized IR guard call sites, guard declarations and executable size,
  - compile wall time (median of timed runs after one warmup),
  - execution wall time (median/min/max of timed runs after one warmup),
  - peak working set on Windows when the platform API is available.

Only Python's standard library is used. Temporary files live under the system
temp directory and are removed before exit.
"""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import math
import os
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ITERATIONS = 1_000_000

PROGRAMS = {
    "unverified": """int function work(int value) {
    return value + 1;
}

int function main() {
    var int total = 0;
    var int i = 0;
    while (i < %d) {
        total = total + work(1);
        i = i + 1;
    }
    print(total);
    return 0;
}
""" % ITERATIONS,
    "statically_proven": """int function work(int value) {
    int limit = 10;
    verify runtime { assert limit == 10; }
    return value + 1;
}

int function main() {
    var int total = 0;
    var int i = 0;
    while (i < %d) {
        total = total + work(1);
        i = i + 1;
    }
    print(total);
    return 0;
}
""" % ITERATIONS,
    "dynamically_guarded": """int function work(int value) {
    verify runtime { assert value > 0; }
    return value + 1;
}

int function main() {
    var int total = 0;
    var int i = 0;
    while (i < %d) {
        total = total + work(1);
        i = i + 1;
    }
    print(total);
    return 0;
}
""" % ITERATIONS,
}


def run(cmd, cwd=None, env=None):
    start = time.perf_counter()
    proc = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True)
    elapsed = time.perf_counter() - start
    return proc.returncode, proc.stdout, proc.stderr, elapsed


def median_of(cmd, runs, cwd=None, env=None):
    times = []
    last = None
    for _ in range(runs + 1):
        code, out, err, elapsed = run(cmd, cwd=cwd, env=env)
        if code != 0:
            raise RuntimeError(
                f"command failed ({code}): {cmd}\nstdout: {out.decode(errors='replace')}"
                f"\nstderr: {err.decode(errors='replace')}"
            )
        if last is not None:
            times.append(elapsed)
        last = (out, err)
    return {
        "median_ms": statistics.median(times) * 1000.0,
        "min_ms": min(times) * 1000.0,
        "max_ms": max(times) * 1000.0,
        "runs": runs,
    }, last[0]


class PROCESS_MEMORY_COUNTERS(ctypes.Structure):
    _fields_ = [
        ("cb", ctypes.c_ulong),
        ("PageFaultCount", ctypes.c_ulong),
        ("PeakWorkingSetSize", ctypes.c_size_t),
        ("WorkingSetSize", ctypes.c_size_t),
        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
        ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
        ("PagefileUsage", ctypes.c_size_t),
        ("PeakPagefileUsage", ctypes.c_size_t),
    ]


def run_and_measure_peak(exe):
    if os.name != "nt":
        return None
    process = subprocess.Popen([str(exe)], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    handle = ctypes.windll.kernel32.OpenProcess(0x0400 | 0x0010, False, process.pid)
    peak = None
    try:
        out, err = process.communicate(timeout=120)
        if process.returncode != 0:
            raise RuntimeError(f"benchmark program failed ({process.returncode}): {err!r}")
        if handle:
            counters = PROCESS_MEMORY_COUNTERS()
            counters.cb = ctypes.sizeof(counters)
            if ctypes.windll.psapi.GetProcessMemoryInfo(
                handle, ctypes.byref(counters), counters.cb
            ):
                peak = int(counters.PeakWorkingSetSize)
    finally:
        if handle:
            ctypes.windll.kernel32.CloseHandle(handle)
    return peak


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", default="build/msvc-dev/bin/nirqoba.exe")
    parser.add_argument("--output", default="benchmarks/nve/results-runtime-1.185-beta.json")
    parser.add_argument("--runs", type=int, default=7)
    parser.add_argument("--keep-temp", action="store_true")
    args = parser.parse_args()

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        raise SystemExit(f"compiler not found: {compiler}")
    platform_label = f"{platform.system()} {platform.machine()} ({platform.platform()})"
    results = {
        "milestone": "NVE Phase 7 runtime enforcement (1.185-beta)",
        "methodology": {
            "iterations_per_program": ITERATIONS,
            "timed_runs_after_one_warmup": args.runs,
            "compiler": str(compiler),
            "compile_args": ["-O2"],
            "clock": "time.perf_counter around subprocess run for compile and execution",
            "peak_working_set": "Windows GetProcessMemoryInfo AFTER process exit (peak retained on handle)" if os.name == "nt" else "unavailable on this platform",
            "source_digests": "sha256 of generated source files",
            "notes": "Single host run; wall times are medians of timed runs and are intended for relative path comparison, not as absolute guarantees.",
        },
        "platform": platform_label,
        "programs": {},
    }

    temp_root = Path(tempfile.mkdtemp(prefix="nirqoba_nve_runtime_bench_"))
    try:
        for name, source in PROGRAMS.items():
            source_path = temp_root / f"{name}.nrqba"
            out_dir = temp_root / f"out_{name}"
            out_dir.mkdir(parents=True, exist_ok=True)
            source_path.write_text(source, encoding="utf-8", newline="\n")
            digest = hashlib.sha256(source.encode("utf-8")).hexdigest()

            compile_times = []
            guard_calls = None
            # Warmup compile + timed compiles (default build, -O2).
            for index in range(args.runs + 1):
                code, out, err, elapsed = run(
                    [str(compiler), "build", str(source_path), "--out-dir", str(out_dir), "-O2"]
                )
                if code != 0:
                    raise RuntimeError(
                        f"compile failed for {name}: {err.decode(errors='replace')}"
                    )
                if index > 0:
                    compile_times.append(elapsed)

            ir_code, ir_out, ir_err, _ = run(
                [str(compiler), "build", str(source_path), "--out-dir",
                 str(temp_root / f"ir_{name}"), "--emit=llvm", "-O2"]
            )
            if ir_code != 0:
                raise RuntimeError(
                    f"optimized IR emission failed for {name}: {ir_err.decode(errors='replace')}"
                )
            ir_text = ir_out.decode(errors="replace")
            # Count emitted call sites, not the declaration or string literals.
            guard_calls = ir_text.count("call void @nrq_nve_guard(")
            guard_declarations = ir_text.count("declare void @nrq_nve_guard(")

            exe_suffix = ".exe" if os.name == "nt" else ""
            exe = out_dir / f"{name}{exe_suffix}"
            if not exe.exists():
                matches = [p for p in out_dir.iterdir() if p.suffix in ("", ".exe")]
                if not matches:
                    raise RuntimeError(f"no executable produced for {name}")
                exe = matches[0]

            env = os.environ.copy()
            env.pop("NIRQOBA_NVE_MAX_GUARDS", None)
            env.pop("NIRQOBA_NVE_DEADLINE_MS", None)
            run_stats, program_stdout = median_of([str(exe)], args.runs, env=env)
            expected_stdout = f"{ITERATIONS * 2}\n".encode()
            if program_stdout != expected_stdout:
                raise RuntimeError(
                    f"unexpected benchmark output for {name}: {program_stdout!r}"
                )
            peak_working_set = run_and_measure_peak(exe)
            compile_stats = {
                "median_ms": statistics.median(compile_times) * 1000.0,
                "min_ms": min(compile_times) * 1000.0,
                "max_ms": max(compile_times) * 1000.0,
                "runs": args.runs,
            }
            results["programs"][name] = {
                "source_sha256": digest,
                "optimized_ir_nrq_nve_guard_call_sites": guard_calls,
                "optimized_ir_nrq_nve_guard_declarations": guard_declarations,
                "executable_bytes": exe.stat().st_size,
                "compile": compile_stats,
                "run": run_stats,
                "peak_working_set_bytes": peak_working_set,
                "verified_stdout": program_stdout.decode().strip(),
            }

        base = results["programs"]["unverified"]
        for name in ("statically_proven", "dynamically_guarded"):
            entry = results["programs"][name]
            entry["relative_to_unverified"] = {
                "run_median_ratio": entry["run"]["median_ms"] / base["run"]["median_ms"],
                "run_median_delta_ms": entry["run"]["median_ms"] - base["run"]["median_ms"],
                "compile_median_delta_ms": entry["compile"]["median_ms"] - base["compile"]["median_ms"],
                "executable_bytes_delta": entry["executable_bytes"] - base["executable_bytes"],
                "peak_working_set_bytes_delta": (
                    None
                    if entry["peak_working_set_bytes"] is None
                    or base["peak_working_set_bytes"] is None
                    else entry["peak_working_set_bytes"] - base["peak_working_set_bytes"]
                ),
            }
        results["guard_overhead_vs_unverified"] = results["programs"]["dynamically_guarded"]["relative_to_unverified"]
        results["instrumentation_overhead_static_vs_unverified"] = results["programs"]["statically_proven"]["relative_to_unverified"]

        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(results, indent=2))
    finally:
        if not args.keep_temp:
            shutil.rmtree(temp_root, ignore_errors=True)


if __name__ == "__main__":
    main()
