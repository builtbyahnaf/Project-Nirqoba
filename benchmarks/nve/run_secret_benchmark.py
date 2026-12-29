#!/usr/bin/env python3
"""NVE Phase 8.2 secret-handling compile-time/runtime/zeroization benchmark.

See the README section for the workload definitions and interpretation. Only
Python's standard library is used; temporary files stay in the system temp
directory and are removed unless --keep-temp is passed.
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

try:
    from ctypes import wintypes
except ImportError:  # pragma: no cover - non-Windows hosts
    wintypes = None

COMPILE_FUNCTIONS = 15
DEFAULT_ALLOC_ITERATIONS = 200_000
DEFAULT_GUARD_ITERATIONS = 2_000_000
OPTIMIZATION_MODES = {
    "o2": ["-O2"],
    "o2_ipo_aggressive": ["-O2", "--ipo=aggressive"],
}


def ordinary_source():
    lines = []
    for i in range(COMPILE_FUNCTIONS):
        lines += [
            f"int function compute_{i}(int x) {{",
            f"    int a = x + {i + 1};",
            "    int b = a * 2;",
            "    if (b > 10) { b = b - 5; } else { b = b + 3; }",
            "    return b;",
            "}",
        ]
    lines += ["int function main() {", "    var int total = 0;"]
    for i in range(COMPILE_FUNCTIONS):
        lines.append(f"    total = total + compute_{i}({i});")
    lines += ["    print(total);", "    return 0;", "}"]
    return "\n".join(lines) + "\n"


def advisory_secret_source():
    lines = ["import secret;", ""]
    for i in range(COMPILE_FUNCTIONS):
        lines += [
            f"void function leak_{i}() {{",
            f'    var string_owned s = classify("bench-secret-{i}" + "");',
            "    print(s);",
            "}",
        ]
    lines += ["int function main() {"]
    for i in range(COMPILE_FUNCTIONS):
        lines.append(f"    leak_{i}();")
    lines += ["    return 0;", "}"]
    return "\n".join(lines) + "\n"


def explicit_compile_source():
    lines = ["import secret;", ""]
    for i in range(COMPILE_FUNCTIONS):
        lines += [
            f"string_owned function safe_{i}(string_owned raw) {{",
            "    var string_owned s = classify(raw);",
            "    var string_owned public_value = require_public(declassify(s));",
            "    return redact(public_value);",
            "}",
        ]
    lines += ["int function main() {"]
    for i in range(COMPILE_FUNCTIONS):
        lines.append(f'    print(safe_{i}("bench-{i}" + ""));')
    lines += ["    return 0;", "}"]
    return "\n".join(lines) + "\n"


def statically_proven_source(iterations):
    return f"""import secret;

int function work(string_owned raw) {{
    verify runtime {{ assert 1 == 1; }}
    var int[4] a = [10, 20, 30, 40];
    var string_owned s = classify(raw);
    if (s.length == 0) {{ print("empty" + ""); }}
    return a[2];
}}

int function main() {{
    var int total = 0;
    var int i = 0;
    while (i < {iterations}) {{
        total = total + work("x" + "");
        i = i + 1;
    }}
    print(total);
    return 0;
}}
"""


def runtime_enforced_source(iterations):
    return f"""int function work(int index) {{
    verify runtime {{ assert 1 == 1; }}
    var int[4] a = [10, 20, 30, 40];
    return a[index];
}}

int function main() {{
    var int total = 0;
    var int i = 0;
    while (i < {iterations}) {{
        total = total + work(2);
        i = i + 1;
    }}
    print(total);
    return 0;
}}
"""


def s3_lifecycle_source(mode, iterations):
    lines = ["import secret;" if mode != "s3_ordinary_control" else "", ""]
    if mode == "s3_ownership_transfer":
        lines += [
            "owned secure byte* function take_ownership(owned secure byte* storage) {",
            "    return storage;",
            "}",
            "",
        ]
    lines += [
        "int function main() {",
        "    var int count = 0;",
        "    var int i = 0;",
        f"    while (i < {iterations}) {{",
    ]
    if mode == "s3_ordinary_control":
        lines += [
            "        var byte* p = memory.allocate<byte>(32);",
            "        p[0] = 1 as byte;",
            "        memory.deallocate(p);",
        ]
    else:
        lines += [
            "        var first = acquire<byte>(32u64);",
            "        first[0] = 1 as byte;",
        ]
        if mode == "s3_stdlib_acquire_zero_release":
            lines += [
                "        zero<byte>(first, 32u64);",
                "        release<byte>(first);",
            ]
        elif mode == "s3_stdlib_duplicate":
            lines += [
                "        var second = duplicate<byte>(first, 32u64);",
                "        second[0] = 2 as byte;",
                "        zero<byte>(second, 32u64);",
                "        release<byte>(first);",
                "        release<byte>(second);",
            ]
        else:
            lines += [
                "        var second = take_ownership(first);",
                "        zero<byte>(second, 32u64);",
                "        release<byte>(second);",
            ]
    lines += [
        "        count = count + 1;",
        "        i = i + 1;",
        "    }",
        "    print(count);",
        "    return 0;",
        "}",
    ]
    return "\n".join(lines) + "\n"


def allocation_source(mode, iterations):
    lines = ["int function main() {", "    var int sum = 0;", "    var int i = 0;"]
    lines.append(f"    while (i < {iterations}) {{")
    if mode == "ordinary_alloc_release":
        lines += [
            "        var byte* p = memory.allocate<byte>(32);",
            "        p[0] = 1 as byte;",
            "        sum = sum + (p[0] as int);",
            "        memory.deallocate(p);",
        ]
    elif mode == "sensitive_alloc_cleanup":
        lines += [
            "        var byte* p = memory.secure_allocate<byte>(32);",
            "        p[0] = 1 as byte;",
            "        sum = sum + (p[0] as int);",
            "        memory.secure_release(p);",
        ]
    else:
        lines += [
            "        var byte* p = memory.secure_allocate<byte>(32);",
            "        p[0] = 1 as byte;",
            "        sum = sum + (p[0] as int);",
            "        memory.secure_zero(p, 32);",
            "        memory.secure_release(p);",
        ]
    lines += [
        "        i = i + 1;",
        "    }",
        "    print(sum);",
        "    return 0;",
        "}",
    ]
    return "\n".join(lines) + "\n"


class ProcessMemoryCounters(ctypes.Structure):
    _fields_ = [
        ("cb", wintypes.DWORD),
        ("PageFaultCount", wintypes.DWORD),
        ("PeakWorkingSetSize", ctypes.c_size_t),
        ("WorkingSetSize", ctypes.c_size_t),
        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
        ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
        ("PagefileUsage", ctypes.c_size_t),
        ("PeakPagefileUsage", ctypes.c_size_t),
    ]


if sys.platform == "win32":
    psapi = ctypes.WinDLL("psapi", use_last_error=True)
    GetProcessMemoryInfo = psapi.GetProcessMemoryInfo
    GetProcessMemoryInfo.argtypes = [
        wintypes.HANDLE,
        ctypes.POINTER(ProcessMemoryCounters),
        wintypes.DWORD,
    ]
    GetProcessMemoryInfo.restype = wintypes.BOOL
else:
    GetProcessMemoryInfo = None


def peak_working_set(process_handle):
    if GetProcessMemoryInfo is None or process_handle is None:
        return None
    counters = ProcessMemoryCounters()
    counters.cb = ctypes.sizeof(ProcessMemoryCounters)
    if GetProcessMemoryInfo(process_handle, ctypes.byref(counters), counters.cb):
        return int(counters.PeakWorkingSetSize)
    return None


def timed_run(command, timeout=180):
    start = time.perf_counter()
    proc = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    elapsed = time.perf_counter() - start
    return proc.returncode, elapsed, proc.stdout, proc.stderr


def measured_peak_run(command, timeout=180):
    if sys.platform != "win32":
        return None
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        process = subprocess.Popen(command, stdout=out, stderr=err)
        handle = getattr(process, "_handle", None)
        peak = None
        deadline = time.perf_counter() + timeout
        try:
            while process.poll() is None:
                if time.perf_counter() > deadline:
                    process.kill()
                    raise RuntimeError(f"timeout measuring peak working set: {command}")
                current = peak_working_set(handle)
                if current is not None:
                    peak = current if peak is None else max(peak, current)
                time.sleep(0.001)
            current = peak_working_set(handle)
            if current is not None:
                peak = current if peak is None else max(peak, current)
        finally:
            # Popen owns the process handle and closes it when this object is
            # released; closing it here made Python 3.12 report a duplicate-close
            # exception and polluted the benchmark log.
            pass
        return peak


def median_stats(samples):
    return {
        "median_ms": round(statistics.median(samples) * 1000.0, 3),
        "min_ms": round(min(samples) * 1000.0, 3),
        "max_ms": round(max(samples) * 1000.0, 3),
    }


def compile_runs(compiler, command_args, runs, expect_success=True, expect_code=0):
    samples = []
    last_out = b""
    last_err = b""
    code = 0
    for index in range(runs + 1):
        code, elapsed, out, err = timed_run([str(compiler)] + command_args)
        last_out, last_err = out, err
        if expect_success:
            if code != 0:
                raise RuntimeError(
                    f"compile failed ({code}): {' '.join(command_args)}\n"
                    f"{err.decode('utf-8', errors='replace')[:2000]}"
                )
        else:
            if code != expect_code:
                raise RuntimeError(
                    f"expected exit {expect_code} but got {code}: {' '.join(command_args)}\n"
                    f"{err.decode('utf-8', errors='replace')[:2000]}"
                )
        if index > 0:
            samples.append(elapsed)
    stats = median_stats(samples)
    stats["runs"] = runs
    stats["exit_code"] = code
    return stats, last_out, last_err


def compiler_version(compiler):
    result = subprocess.run([str(compiler), "version"], capture_output=True)
    if result.returncode != 0:
        return result.stderr.decode("utf-8", errors="replace").strip()
    lines = result.stdout.decode("utf-8", errors="replace").strip().splitlines()
    return lines[0] if lines else ""


def find_executable(out_dir):
    matches = [
        p for p in out_dir.iterdir()
        if p.is_file() and p.suffix in ("", ".exe")
    ]
    if not matches:
        raise RuntimeError(f"no executable produced in {out_dir}")
    return matches[0]


def guard_call_sites(ir_text):
    return ir_text.count("call void @nrq_nve_guard(")


def secure_runtime_calls(ir_text):
    def count_calls(symbol):
        return len(re.findall(r"\bcall\b[^\n]*@" + re.escape(symbol) + r"\(", ir_text))

    return {
        "nrq_memory_secure_allocate": count_calls("nrq_memory_secure_allocate"),
        "nrq_memory_secure_zero": count_calls("nrq_memory_secure_zero"),
        "nrq_memory_secure_release": count_calls("nrq_memory_secure_release"),
    }


def emit_ir(compiler, source_path, out_dir, optimization_args):
    out_dir.mkdir(parents=True, exist_ok=True)
    code, _elapsed, out, err = timed_run(
        [str(compiler), "build", str(source_path), "--out-dir", str(out_dir),
         "--emit=llvm"] + optimization_args
    )
    if code != 0:
        raise RuntimeError(
            f"IR emission failed ({code}): {err.decode('utf-8', errors='replace')[:1000]}"
        )
    return out.decode("utf-8", errors="replace")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="build/msvc-dev/bin/nirqoba.exe")
    parser.add_argument("--output", default="benchmarks/nve/results-secret-1.242-beta.json")
    parser.add_argument("--compile-runs", type=int, default=5)
    parser.add_argument("--runtime-runs", type=int, default=7)
    parser.add_argument("--alloc-iterations", type=int, default=DEFAULT_ALLOC_ITERATIONS)
    parser.add_argument("--guard-iterations", type=int, default=DEFAULT_GUARD_ITERATIONS)
    parser.add_argument("--keep-temp", action="store_true")
    args = parser.parse_args()

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        raise SystemExit(f"compiler not found: {compiler}")
    std_dir = (Path(__file__).resolve().parents[2] / "lib" / "std").resolve()
    module_args = ["--module-path", str(std_dir)] if std_dir.exists() else []

    results = {
        "milestone": "NVE S3 secret ownership, lifecycle and secure memory (1.242-beta)",
        "platform": f"{platform.system()} {platform.machine()} ({platform.platform()})",
        "compiler": str(compiler),
        "compiler_version": compiler_version(compiler),
        "methodology": {
            "compile_runs": f"median/min/max of {args.compile_runs} timed runs after 1 warmup",
            "runtime_runs": f"median/min/max of {args.runtime_runs} timed runs after 1 warmup",
            "compile_args": {
                "o2": ["-O2"],
                "o2_ipo_aggressive": ["-O2", "--ipo=aggressive"],
                "extra": module_args + ["--nve-policy=enforce where noted"],
            },
            "alloc_iterations": args.alloc_iterations,
            "guard_iterations": args.guard_iterations,
            "clock": "time.perf_counter around subprocess execution",
            "peak_working_set": (
                "Windows GetProcessMemoryInfo sampled during a separate process run"
                if sys.platform == "win32"
                else "unavailable on this platform"
            ),
            "guard_count": "call instructions to @nrq_nve_guard in emitted optimized LLVM IR",
            "ir_emission": "build --emit=llvm with the same optimization flags; counts are textual call sites",
            "source_digests": "sha256 of generated source files",
            "notes": (
                "Single-host measurements for relative path comparison, not a portable "
                "performance guarantee. Secret analysis is compile-time only: no secret "
                "runtime metadata or secret-specific guard is emitted in any workload; "
                "the runtime_enforced_guard workload measures the existing Phase 8.1 "
                "NVE bounds guard as a control. secure_release zeroes the tracked "
                "allocation before deallocation; the zeroization workload performs one "
                "additional explicit secure_zero pass. The S3 workloads compile under "
                "--nve-policy=enforce and use stdlib secret.acquire/zero/release, "
                "secret.duplicate, and an owned secure-pointer transfer against an "
                "ordinary memory.allocate/deallocate control."
            ),
        },
        "compile_workloads": {},
        "runtime_workloads": {},
    }

    temp_root = Path(tempfile.mkdtemp(prefix="nirqoba_nve_secret_bench_"))
    try:
        # Compile-time workload sources and policies.
        sources = {
            "ordinary_unannotated": ordinary_source(),
            "advisory_secret_sensitive": advisory_secret_source(),
            "explicit_compile_analysis": explicit_compile_source(),
        }
        for name, source in sources.items():
            source_path = temp_root / f"{name}.nrqba"
            source_path.write_text(source, encoding="utf-8", newline="\n")
            entry = {
                "source_sha256": hashlib.sha256(source.encode("utf-8")).hexdigest(),
                "modes": {},
            }
            for mode_name, opt_args in OPTIMIZATION_MODES.items():
                out_dir = temp_root / f"compile-{name}-{mode_name}"
                out_dir.mkdir()
                command = ["build", str(source_path), "--out-dir", str(out_dir)] + module_args
                if name == "explicit_compile_analysis":
                    command.append("--nve-policy=enforce")
                command += opt_args
                stats, _out, err = compile_runs(compiler, command, args.compile_runs)
                ir = emit_ir(compiler, source_path, temp_root / f"ir-{name}-{mode_name}", opt_args
                             + module_args + (["--nve-policy=enforce"]
                                              if name == "explicit_compile_analysis" else []))
                exe = find_executable(out_dir)
                entry["modes"][mode_name] = {
                    **stats,
                    "executable_bytes": exe.stat().st_size,
                    "guard_calls": guard_call_sites(ir),
                    "runtime_enforced": 0,
                    "secret_runtime_metadata_bytes": 0,
                    "security_warning_count": err.count(b"warning[NRQ4110]"),
                    "error_count": err.count(b"error["),
                }
            results["compile_workloads"][name] = entry

        # Enforce-mode rejected leak: compile fails closed with NRQ3060.
        rejected_source = temp_root / "advisory_secret_sensitive.nrqba"
        rejected = {"source_sha256": hashlib.sha256(
            advisory_secret_source().encode("utf-8")).hexdigest(), "modes": {}}
        for mode_name, opt_args in OPTIMIZATION_MODES.items():
            out_dir = temp_root / f"compile-rejected-{mode_name}"
            out_dir.mkdir()
            command = (
                ["build", str(rejected_source), "--out-dir", str(out_dir)]
                + module_args + ["--nve-policy=enforce"] + opt_args
            )
            stats, _out, err = compile_runs(
                compiler, command, args.compile_runs, expect_success=False, expect_code=1
            )
            rejected["modes"][mode_name] = {
                **stats,
                "executable_produced": any(
                    p.is_file() and p.suffix in ("", ".exe") for p in out_dir.iterdir()
                ),
                "diagnostic_contains_NRQ3060": b"NRQ3060" in err,
                "diagnostic_contains_NRQ4110": b"NRQ4110" in err,
            }
        results["compile_workloads"]["secret_enforce_rejected"] = rejected

        # Runtime workloads: compile, check IR, run each optimization mode.
        runtime_programs = {
            "statically_proven_guard": statically_proven_source(args.guard_iterations),
            "runtime_enforced_guard": runtime_enforced_source(args.guard_iterations),
            "ordinary_alloc_release": allocation_source(
                "ordinary_alloc_release", args.alloc_iterations),
            "sensitive_alloc_cleanup": allocation_source(
                "sensitive_alloc_cleanup", args.alloc_iterations),
            "zeroization": allocation_source("zeroization", args.alloc_iterations),
            "s3_stdlib_acquire_zero_release": s3_lifecycle_source(
                "s3_stdlib_acquire_zero_release", args.alloc_iterations),
            "s3_stdlib_duplicate": s3_lifecycle_source(
                "s3_stdlib_duplicate", args.alloc_iterations),
            "s3_ownership_transfer": s3_lifecycle_source(
                "s3_ownership_transfer", args.alloc_iterations),
            "s3_ordinary_control": s3_lifecycle_source(
                "s3_ordinary_control", args.alloc_iterations),
        }
        expected_stdout = {
            "statically_proven_guard": f"{30 * args.guard_iterations}\n".encode(),
            "runtime_enforced_guard": f"{30 * args.guard_iterations}\n".encode(),
            "ordinary_alloc_release": f"{args.alloc_iterations}\n".encode(),
            "sensitive_alloc_cleanup": f"{args.alloc_iterations}\n".encode(),
            "zeroization": f"{args.alloc_iterations}\n".encode(),
            "s3_stdlib_acquire_zero_release": f"{args.alloc_iterations}\n".encode(),
            "s3_stdlib_duplicate": f"{args.alloc_iterations}\n".encode(),
            "s3_ownership_transfer": f"{args.alloc_iterations}\n".encode(),
            "s3_ordinary_control": f"{args.alloc_iterations}\n".encode(),
        }
        for name, source in runtime_programs.items():
            source_path = temp_root / f"{name}.nrqba"
            source_path.write_text(source, encoding="utf-8", newline="\n")
            entry = {
                "source_sha256": hashlib.sha256(source.encode("utf-8")).hexdigest(),
                "modes": {},
            }
            enforce_workload = name == "statically_proven_guard" or name.startswith("s3_")
            if enforce_workload:
                entry["nve_policy"] = "enforce"
            elif name == "runtime_enforced_guard":
                entry["nve_policy"] = "default"
            for mode_name, opt_args in OPTIMIZATION_MODES.items():
                out_dir = temp_root / f"runtime-{name}-{mode_name}"
                out_dir.mkdir()
                policy_args = ["--nve-policy=enforce"] if enforce_workload else []
                command = (
                    ["build", str(source_path), "--out-dir", str(out_dir)]
                    + module_args + policy_args + opt_args
                )
                compile_stats, _out, compile_err = compile_runs(
                    compiler, command, args.compile_runs
                )
                ir = emit_ir(
                    compiler, source_path, temp_root / f"ir-runtime-{name}-{mode_name}",
                    opt_args + module_args + policy_args,
                )
                exe = find_executable(out_dir)
                run_times = []
                peak = None
                for index in range(args.runtime_runs + 1):
                    code, elapsed, out, err = timed_run([str(exe)])
                    if code != 0:
                        raise RuntimeError(
                            f"runtime workload {name} failed ({code}): "
                            f"{err.decode('utf-8', errors='replace')[:1000]}"
                        )
                    if out != expected_stdout[name]:
                        raise RuntimeError(
                            f"unexpected output for {name}: {out!r} != {expected_stdout[name]!r}"
                        )
                    if index > 0:
                        run_times.append(elapsed)
                peak = measured_peak_run([str(exe)])
                run_stats = median_stats(run_times)
                run_stats["runs"] = args.runtime_runs
                run_stats["stderr"] = err.decode("utf-8", errors="replace").strip()
                iterations = (
                    args.guard_iterations
                    if name.endswith("_guard")
                    else args.alloc_iterations
                )
                entry["modes"][mode_name] = {
                    "compile": compile_stats,
                    "compile_security_warning_count": compile_err.count(b"warning[NRQ4110]"),
                    "executable_bytes": exe.stat().st_size,
                    "guard_calls": guard_call_sites(ir),
                    "secure_runtime_calls": secure_runtime_calls(ir),
                    "runtime_enforced": 1 if name == "runtime_enforced_guard" else 0,
                    "secret_runtime_metadata_bytes": 0,
                    "iterations": iterations,
                    "run": run_stats,
                    "run_median_ms": run_stats["median_ms"],
                    "ns_per_iteration": round(run_stats["median_ms"] * 1e6 / iterations, 3),
                    "peak_working_set_bytes": peak,
                    "verified_stdout": expected_stdout[name].decode().strip(),
                }
            results["runtime_workloads"][name] = entry

        # Derived comparisons for the record.
        base = results["runtime_workloads"]["ordinary_alloc_release"]
        sensitive = results["runtime_workloads"]["sensitive_alloc_cleanup"]
        zero = results["runtime_workloads"]["zeroization"]
        zero_cost = {}
        for mode_name in OPTIMIZATION_MODES:
            b = base["modes"][mode_name]
            s = sensitive["modes"][mode_name]
            z = zero["modes"][mode_name]
            zero_cost[mode_name] = {
                "ordinary_ns_per_iteration": b["ns_per_iteration"],
                "sensitive_alloc_cleanup_ns_per_iteration": s["ns_per_iteration"],
                "zeroization_ns_per_iteration": z["ns_per_iteration"],
                "secure_release_vs_ordinary_delta_ns": round(
                    s["ns_per_iteration"] - b["ns_per_iteration"], 3),
                "explicit_secure_zero_extra_delta_ns": round(
                    z["ns_per_iteration"] - s["ns_per_iteration"], 3),
                "zeroization_survives_ir": (
                    z["secure_runtime_calls"]["nrq_memory_secure_zero"] >= 1
                    and z["secure_runtime_calls"]["nrq_memory_secure_release"] >= 1
                ),
            }
        results["zeroization_cost"] = zero_cost

        s3_control = results["runtime_workloads"]["s3_ordinary_control"]
        s3_workloads = [
            "s3_stdlib_acquire_zero_release",
            "s3_stdlib_duplicate",
            "s3_ownership_transfer",
        ]
        s3_cost = {}
        for mode_name in OPTIMIZATION_MODES:
            control = s3_control["modes"][mode_name]
            entry = {"ordinary_control_ns_per_iteration": control["ns_per_iteration"]}
            for name in s3_workloads:
                workload = results["runtime_workloads"][name]["modes"][mode_name]
                calls = workload["secure_runtime_calls"]
                if name == "s3_stdlib_duplicate":
                    ir_ok = (calls["nrq_memory_secure_allocate"] >= 2
                             and calls["nrq_memory_secure_zero"] >= 1
                             and calls["nrq_memory_secure_release"] >= 2)
                else:
                    ir_ok = (calls["nrq_memory_secure_allocate"] >= 1
                             and calls["nrq_memory_secure_zero"] >= 1
                             and calls["nrq_memory_secure_release"] >= 1)
                entry[name + "_ns_per_iteration"] = workload["ns_per_iteration"]
                entry[name + "_vs_control_delta_ns"] = round(
                    workload["ns_per_iteration"] - control["ns_per_iteration"], 3)
                entry[name + "_survives_ir"] = ir_ok
            s3_cost[mode_name] = entry
        results["s3_lifecycle_cost"] = s3_cost

        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(results, indent=2))
    finally:
        if not args.keep_temp:
            shutil.rmtree(temp_root, ignore_errors=True)


if __name__ == "__main__":
    main()
