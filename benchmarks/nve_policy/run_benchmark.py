#!/usr/bin/env python3
"""Reproducible opt-in NVE policy benchmark for 1.193-beta.

Measures the policy matrix without fabricating rows:

  ordinary_unverified          No NVE clauses or modeled sensitive sinks.
  ordinary_advisory            Cold modeled input -> filesystem sink; default
                               advisory policy emits NRQ4105 with no runtime guard.
  compile_time_analysis        Cold reviewed-sanitizer provenance flow; analysis
                               runs at compile time with no runtime instrumentation.
  statically_proven            Explicit verify runtime clause proven statically;
                               zero runtime guard calls.
  runtime_enforced             Explicit unresolved verify runtime clause; one
                               runtime guard path executes per call.
  hybrid                       Explicit verify hybrid clauses; one proven and one
                               unresolved obligation.

For every scenario the harness records:
  - check wall time and peak working set (compiler analysis only),
  - build wall time, build peak working set and executable size,
  - optimized LLVM IR guard call/declaration counts, NVE manifest metadata,
    optimized IR size (optimization-quality proxy; runtime is measured separately),
  - executable run wall time (median/min/max) and loop throughput,
  - advisory stderr summary (NRQ4105 presence, policy summary line).

The NCA overhead row is explicitly recorded as unmeasured because NCA lives in
a separate repository and only its integration contract is present here.

Only Python's standard library is used. Temporary files are created under the
repository's benchmark directory so standard-library module resolution matches
normal Nirqoba builds, and are removed before exit unless --keep-temp is given.
"""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import json
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ITERATIONS = 1_000_000

HOT_LOOP = """int function main() {
    var int total = 0;
    var int i = 0;
    while (i < %d) {
        total = total + work(1);
        i = i + 1;
    }
    print(total);
    return 0;
}
""" % ITERATIONS

PROGRAMS = {
    "ordinary_unverified": """int function work(int value) {
    return value + 1;
}

""" + HOT_LOOP,
    "ordinary_advisory": """import fs;

int function work(int value) {
    return value + 1;
}

int function vulnerable() {
    fs.remove_file(input());
    return 0;
}

""" + HOT_LOOP,
    "compile_time_analysis": """import fs;
import sanitize;

extern string_owned function evil_source();

int function work(int value) {
    return value + 1;
}

int function sanitized_flow() {
    fs.remove_file(sanitize.path_segment(evil_source()));
    return 0;
}

""" + HOT_LOOP,
    "statically_proven": """int function work(int value) {
    int limit = 10;
    verify runtime { assert limit == 10; }
    return value + 1;
}

""" + HOT_LOOP,
    "runtime_enforced": """int function work(int value) {
    verify runtime { assert value > 0; }
    return value + 1;
}

""" + HOT_LOOP,
    "hybrid": """int function work(int value) {
    int limit = 10;
    verify hybrid {
        require limit == 10;
        require value > 0;
    }
    return value + 1;
}

""" + HOT_LOOP,
}

EXPECTED_STDOUT = f"{ITERATIONS * 2}\n".encode()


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


def open_process_for_memory(pid: int):
    if os.name != "nt":
        return None
    return ctypes.windll.kernel32.OpenProcess(0x0400 | 0x0010, False, pid)


def read_peak_working_set(handle):
    if not handle:
        return None
    counters = PROCESS_MEMORY_COUNTERS()
    counters.cb = ctypes.sizeof(counters)
    if ctypes.windll.psapi.GetProcessMemoryInfo(
        handle, ctypes.byref(counters), counters.cb
    ):
        return int(counters.PeakWorkingSetSize)
    return None


def run_with_peak(cmd, cwd=None, env=None, timeout=300):
    start = time.perf_counter()
    proc = subprocess.Popen(
        cmd, cwd=cwd, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE
    )
    handle = open_process_for_memory(proc.pid)
    try:
        out, err = proc.communicate(timeout=timeout)
        elapsed = time.perf_counter() - start
        peak = read_peak_working_set(handle)
    finally:
        if handle:
            ctypes.windll.kernel32.CloseHandle(handle)
    return proc.returncode, out, err, elapsed, peak


def time_command(cmd, runs, cwd=None, env=None):
    times = []
    peaks = []
    last = None
    for index in range(runs + 1):
        code, out, err, elapsed, peak = run_with_peak(cmd, cwd=cwd, env=env)
        if code != 0:
            raise RuntimeError(
                f"command failed ({code}): {cmd}\nstdout: {out.decode(errors='replace')}"
                f"\nstderr: {err.decode(errors='replace')}"
            )
        if index > 0:
            times.append(elapsed)
            if peak is not None:
                peaks.append(peak)
        last = (out, err)
    return {
        "median_ms": statistics.median(times) * 1000.0,
        "min_ms": min(times) * 1000.0,
        "max_ms": max(times) * 1000.0,
        "runs": runs,
        "peak_working_set_bytes_median": (
            int(statistics.median(peaks)) if peaks else None
        ),
        "peak_working_set_bytes_max": max(peaks) if peaks else None,
    }, last


def run_program_timed(exe, runs, env=None):
    times = []
    last_stdout = None
    for index in range(runs + 1):
        code, out, err, elapsed, _ = run_with_peak([str(exe)], env=env)
        if code != 0:
            raise RuntimeError(
                f"benchmark program failed ({code}): {exe}\n{err.decode(errors='replace')}"
            )
        if index > 0:
            times.append(elapsed)
            last_stdout = out
        elif last_stdout is None:
            last_stdout = out
    if last_stdout != EXPECTED_STDOUT:
        raise RuntimeError(
            f"unexpected stdout for {exe}: {last_stdout!r}, expected {EXPECTED_STDOUT!r}"
        )
    median_s = statistics.median(times)
    return {
        "median_ms": median_s * 1000.0,
        "min_ms": min(times) * 1000.0,
        "max_ms": max(times) * 1000.0,
        "runs": runs,
        "throughput_iterations_per_second": ITERATIONS / median_s if median_s else None,
    }, last_stdout


def measure_peak_once(exe, env=None):
    code, out, err, _, peak = run_with_peak([str(exe)], env=env)
    if code != 0:
        raise RuntimeError(f"runtime memory run failed for {exe}: {err!r}")
    if out != EXPECTED_STDOUT:
        raise RuntimeError(f"runtime memory run stdout mismatch for {exe}: {out!r}")
    return peak


def analyze_ir(ir_text: str):
    manifest_versions = [
        int(v) for v in re.findall(r"NVE-MANIFEST-V(\d+)", ir_text)
    ]
    record_counts = [
        int(v)
        for v in re.findall(r"NVE-MANIFEST-V\d+\|[0-9a-f]+\|(\d+)", ir_text)
    ]
    return {
        "nrq_nve_guard_call_sites": ir_text.count("call void @nrq_nve_guard("),
        "nrq_nve_guard_declarations": ir_text.count("declare void @nrq_nve_guard("),
        "nrq_nve_reject_guard_call_sites": ir_text.count("call i32 @nrq_nve_reject_guard("),
        "nve_manifest_markers": ir_text.count("NVE-MANIFEST"),
        "nve_manifest_versions": manifest_versions,
        "nve_manifest_record_counts": record_counts,
        "nve_module_metadata_nodes": ir_text.count("!nirqoba.nve"),
        "optimized_ir_bytes": len(ir_text.encode("utf-8")),
    }


def summarize_stderr(stderr: bytes):
    text = stderr.decode(errors="replace")
    policy_lines = [
        line for line in text.splitlines() if line.startswith("nve-policy: ")
    ]
    return {
        "security_warning_lines": len(re.findall(r"warning\[NRQ41\d\d\]", text)),
        "has_nrq4105": "warning[NRQ4105]" in text,
        "has_nrq3060_error": "error[NRQ3060]" in text,
        "policy_summary": policy_lines[-1] if policy_lines else None,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", default="build/msvc-dev/bin/nirqoba.exe")
    parser.add_argument(
        "--output", default="benchmarks/nve_policy/results-windows-relwithdebinfo-1.193-beta.json"
    )
    parser.add_argument("--runs", type=int, default=7)
    parser.add_argument("--configuration-label", default="RelWithDebInfo compiler, -O2")
    parser.add_argument("--opt-level", default="-O2")
    parser.add_argument(
        "--extra-compile-arg",
        action="append",
        default=[],
        help="Additional compiler argument applied to check/build/IR commands (repeatable).",
    )
    parser.add_argument("--keep-temp", action="store_true")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parents[2]
    compiler = Path(args.compiler)
    if not compiler.is_absolute():
        compiler = (repo_root / compiler).resolve()
    if not compiler.exists():
        raise SystemExit(f"compiler not found: {compiler}")

    compile_common = [args.opt_level] + list(args.extra_compile_arg)
    platform_label = f"{platform.system()} {platform.machine()} ({platform.platform()})"
    results = {
        "milestone": "NVE opt-in policy, advisories and fixed rejection (1.193-beta)",
        "configuration_label": args.configuration_label,
        "methodology": {
            "iterations_per_program": ITERATIONS,
            "timed_runs_after_one_warmup": args.runs,
            "compiler": str(compiler),
            "compiler_sha256": hashlib.sha256(compiler.read_bytes()).hexdigest(),
            "compiler_bytes": compiler.stat().st_size,
            "check_args": ["check"] + compile_common,
            "build_args": ["build", "<source>", "--out-dir", "<tmp>"] + compile_common,
            "ir_args": ["build", "<source>", "--emit=llvm"] + compile_common,
            "clock": "time.perf_counter around subprocess run for check, build and execution",
            "peak_working_set": (
                "Windows GetProcessMemoryInfo PeakWorkingSetSize sampled after process exit on a retained handle"
                if os.name == "nt"
                else "unavailable on this platform"
            ),
            "guard_count": "optimized --emit=llvm IR call/declaration counts",
            "metadata": "optimized --emit=llvm IR NVE-MANIFEST markers/version and !nirqoba.nve metadata nodes",
            "optimization_quality": "optimized IR bytes, measured executable runtime and peak working set; no universal overhead claim",
            "baseline": "ordinary_unverified within the same compiler configuration",
            "notes": "Single-host measurement. Wall times are medians of timed runs for relative comparison, not portable performance guarantees. ordinary_advisory imports fs and compile_time_analysis imports fs/sanitize, so their compile-time delta also includes standard-module parsing compared with the import-free ordinary_unverified baseline; statically_proven/runtime_enforced/hybrid are import-free and isolate NVE clause analysis and lowering.",
        },
        "platform": platform_label,
        "matrix": {
            "ordinary_unverified": "measured",
            "ordinary_advisory": "measured",
            "compile_time_analysis": "measured",
            "statically_proven": "measured",
            "runtime_enforced": "measured",
            "hybrid": "measured",
            "nca_overhead": "unmeasured",
            "release_lto": "measured in configuration '%s' (backend is whole-program LTO; --ipo=aggressive is the aggressive IPO configuration)" % args.configuration_label,
        },
        "unmeasured_rows": [
            {
                "row": "nca_overhead",
                "reason": "NCA is a separate repository; only the advisory integration contract (docs/nca/INTEGRATION.md) exists here, so no NCA binary is available to measure.",
            }
        ],
        "scenarios": {},
    }

    temp_root = Path(tempfile.mkdtemp(prefix=".run_", dir=str(Path(__file__).resolve().parent)))
    try:
        for name, source in PROGRAMS.items():
            scenario_dir = temp_root / name
            out_dir = scenario_dir / "out"
            out_dir.mkdir(parents=True, exist_ok=True)
            source_path = scenario_dir / f"{name}.nrqba"
            source_path.write_text(source, encoding="utf-8", newline="\n")
            digest = hashlib.sha256(source.encode("utf-8")).hexdigest()

            check_stats, (check_out, check_err) = time_command(
                [str(compiler), "check", str(source_path)] + compile_common,
                args.runs,
                cwd=str(repo_root),
            )
            build_stats, (build_out, build_err) = time_command(
                [str(compiler), "build", str(source_path), "--out-dir", str(out_dir)]
                + compile_common,
                args.runs,
                cwd=str(repo_root),
            )

            ir_code, ir_out, ir_err, _, _ = run_with_peak(
                [str(compiler), "build", str(source_path), "--emit=llvm"] + compile_common,
                cwd=str(repo_root),
            )
            if ir_code != 0:
                raise RuntimeError(
                    f"optimized IR emission failed for {name}: {ir_err.decode(errors='replace')}"
                )
            ir_analysis = analyze_ir(ir_out.decode(errors="replace"))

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
            run_stats, program_stdout = run_program_timed(exe, args.runs, env=env)
            runtime_peak = measure_peak_once(exe, env=env)

            results["scenarios"][name] = {
                "source_sha256": digest,
                "source_lines": len(source.splitlines()),
                "executable_bytes": exe.stat().st_size,
                "check": check_stats,
                "build": build_stats,
                "optimized_ir": ir_analysis,
                "runtime": run_stats,
                "runtime_peak_working_set_bytes": runtime_peak,
                "verified_stdout": program_stdout.decode().strip(),
                "check_stderr": summarize_stderr(check_err),
                "build_stderr": summarize_stderr(build_err),
            }
            print(f"measured {name}", file=sys.stderr)

        base = results["scenarios"]["ordinary_unverified"]
        for name, entry in results["scenarios"].items():
            if name == "ordinary_unverified":
                continue
            entry["relative_to_ordinary_unverified"] = {
                "build_median_delta_ms": entry["build"]["median_ms"] - base["build"]["median_ms"],
                "build_median_ratio": entry["build"]["median_ms"] / base["build"]["median_ms"],
                "check_median_delta_ms": entry["check"]["median_ms"] - base["check"]["median_ms"],
                "check_median_ratio": entry["check"]["median_ms"] / base["check"]["median_ms"],
                "runtime_median_ratio": entry["runtime"]["median_ms"] / base["runtime"]["median_ms"],
                "runtime_median_delta_ms": entry["runtime"]["median_ms"] - base["runtime"]["median_ms"],
                "executable_bytes_delta": entry["executable_bytes"] - base["executable_bytes"],
                "optimized_ir_bytes_delta": (
                    entry["optimized_ir"]["optimized_ir_bytes"]
                    - base["optimized_ir"]["optimized_ir_bytes"]
                ),
            }

        output = Path(args.output)
        if not output.is_absolute():
            output = repo_root / output
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(results, indent=2))
    finally:
        if not args.keep_temp:
            shutil.rmtree(temp_root, ignore_errors=True)


if __name__ == "__main__":
    main()
