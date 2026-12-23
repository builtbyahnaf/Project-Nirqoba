#!/usr/bin/env python3
"""Paired A/B benchmark of two nirqoba_runtime library builds.

The benchmark program is compiled once against each runtime library and the two
binaries are run alternately (A, B, B, A, ...) over a number of sessions. Each
session contributes one sample per metric to each side, so host drift is shared
between the two sides instead of accumulating on one of them. The report gives
each side's median and range, the paired delta, how many sessions each side was
faster in, and the ratio of medians.

Only the public C ABI is used, so the same benchmark source compiles against a
baseline library and a candidate library without any source changes.

Usage:
  python benchmarks/runtime_concurrency/run_benchmark.py \
      --baseline-lib PATH/TO/baseline/nirqoba_runtime.lib \
      --baseline-rev 9cdce858 \
      [--candidate-lib build/msvc-dev/lib/nirqoba_runtime.lib] \
      [--candidate-rev <rev>] [--sessions 8] [--out results.json]

Windows uses the pinned MSVC environment from toolchain/toolchain.json. Linux
support is best-effort and expects a c++ compiler (CXX, default c++).
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import os
import pathlib
import platform
import shutil
import statistics
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent
PROJECT = ROOT.parents[1]
SOURCE = ROOT / "runtime_benchmark.cpp"
DEFAULT_CANDIDATE_LIB = PROJECT / "build" / "msvc-dev" / "lib" / "nirqoba_runtime.lib"
DEFAULT_OUT = ROOT / "results.json"
DEFAULT_WORK = ROOT / "build"
WINDOWS_LIBS = [
    "dxgi.lib",
    "ws2_32.lib",
    "crypt32.lib",
    "secur32.lib",
    "user32.lib",
    "gdi32.lib",
    "advapi32.lib",
    "shell32.lib",
    "ole32.lib",
]


def sha256(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def load_toolchain() -> dict:
    path = PROJECT / "toolchain" / "toolchain.json"
    if not path.exists():
        return {}
    try:
        return json.loads(path.read_text(encoding="utf-8-sig"))
    except (OSError, json.JSONDecodeError):
        return {}


def compile_windows(source: pathlib.Path, lib: pathlib.Path, exe: pathlib.Path,
                    work: pathlib.Path) -> None:
    toolchain = load_toolchain()
    vcvars = toolchain.get("vcvars64")
    if not vcvars or not pathlib.Path(vcvars).exists():
        raise SystemExit(
            "toolchain/toolchain.json is missing vcvars64; run scripts/bootstrap.ps1"
        )
    include = PROJECT / "runtime" / "include"
    obj = exe.with_suffix(".obj")
    bat = exe.with_suffix(".bat")
    lines = [
        "@echo off",
        f'call "{vcvars}" >nul',
        "if errorlevel 1 exit /b 1",
        (
            f'cl /nologo /std:c++20 /O2 /MD /EHsc /DNDEBUG '
            f'/DNRQ_RUNTIME_DEBUG_ENABLED=0 /I"{include}" "{source}" '
            f'/Fe:"{exe}" /Fo:"{obj}" /link "{lib}" '
            + " ".join(WINDOWS_LIBS)
        ),
        "exit /b %errorlevel%",
    ]
    bat.write_text("\r\n".join(lines) + "\r\n", encoding="utf-8")
    completed = subprocess.run(
        ["cmd", "/c", str(bat)], cwd=str(work), capture_output=True, text=True
    )
    if completed.returncode != 0 or not exe.exists():
        raise SystemExit(
            f"failed to compile benchmark against {lib}\n"
            f"{completed.stdout}\n{completed.stderr}"
        )


def compile_linux(source: pathlib.Path, lib: pathlib.Path, exe: pathlib.Path,
                  work: pathlib.Path) -> None:
    compiler = os.environ.get("CXX", "c++")
    include = PROJECT / "runtime" / "include"
    command = [
        compiler, "-std=c++20", "-O2", "-pthread",
        f"-I{include}", str(source), str(lib), "-o", str(exe),
    ]
    completed = subprocess.run(command, cwd=str(work), capture_output=True, text=True)
    if completed.returncode != 0 or not exe.exists():
        raise SystemExit(
            f"failed to compile benchmark against {lib}\n"
            f"{completed.stdout}\n{completed.stderr}"
        )


def compile_benchmark(lib: pathlib.Path, exe: pathlib.Path,
                      work: pathlib.Path) -> None:
    work.mkdir(parents=True, exist_ok=True)
    if os.name == "nt":
        compile_windows(SOURCE, lib, exe, work)
    else:
        compile_linux(SOURCE, lib, exe, work)


def parse_output(text: str) -> dict:
    metrics: dict[str, float] = {}
    checksum = None
    done = False
    for raw in text.splitlines():
        line = raw.strip()
        if not line:
            continue
        if line == "benchmark_done":
            done = True
            continue
        parts = line.split()
        if len(parts) != 2:
            raise SystemExit(f"unexpected benchmark output line: {raw!r}")
        name, value = parts
        if name == "checksum":
            checksum = int(value)
            continue
        metrics[name] = float(value)
    if not done or checksum is None:
        raise SystemExit(f"incomplete benchmark output:\n{text}")
    return {"metrics": metrics, "checksum": checksum}


def run_binary(exe: pathlib.Path) -> dict:
    completed = subprocess.run(
        [str(exe.resolve())], capture_output=True, text=True, timeout=600
    )
    if completed.returncode != 0:
        raise SystemExit(
            f"{exe} exited {completed.returncode}\n{completed.stderr}"
        )
    return parse_output(completed.stdout)


def describe_history() -> dict:
    result = {
        "platform": platform.platform(),
        "machine": platform.machine(),
        "processor": os.environ.get("PROCESSOR_IDENTIFIER", platform.processor()),
        "cpu_count": os.cpu_count(),
        "python": platform.python_version(),
    }
    try:
        head = subprocess.run(
            ["git", "rev-parse", "HEAD"], cwd=str(PROJECT),
            capture_output=True, text=True, check=True,
        ).stdout.strip()
        result["git_head"] = head
    except (OSError, subprocess.CalledProcessError):
        pass
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline-lib", required=True,
                        help="baseline nirqoba_runtime.lib")
    parser.add_argument("--candidate-lib", default=str(DEFAULT_CANDIDATE_LIB),
                        help="candidate nirqoba_runtime.lib")
    parser.add_argument("--baseline-rev", default=None)
    parser.add_argument("--candidate-rev", default=None)
    parser.add_argument("--sessions", type=int, default=8,
                        help="number of A/B alternations")
    parser.add_argument("--out", default=str(DEFAULT_OUT))
    parser.add_argument("--work-dir", default=str(DEFAULT_WORK))
    args = parser.parse_args()

    if args.sessions < 2:
        parser.error("--sessions must be at least 2 for a paired comparison")

    baseline_lib = pathlib.Path(args.baseline_lib).resolve()
    candidate_lib = pathlib.Path(args.candidate_lib).resolve()
    if not baseline_lib.exists():
        parser.error(f"baseline library not found: {baseline_lib}")
    if not candidate_lib.exists():
        parser.error(f"candidate library not found: {candidate_lib}")

    work = pathlib.Path(args.work_dir).resolve()
    work.mkdir(parents=True, exist_ok=True)
    baseline_exe = work / "runtime_benchmark_baseline.exe"
    candidate_exe = work / "runtime_benchmark_candidate.exe"
    compile_benchmark(baseline_lib, baseline_exe, work)
    compile_benchmark(candidate_lib, candidate_exe, work)

    a_sessions: list[dict] = []
    b_sessions: list[dict] = []
    for session in range(args.sessions):
        if session % 2 == 0:
            a_sessions.append(run_binary(baseline_exe))
            b_sessions.append(run_binary(candidate_exe))
        else:
            b_sessions.append(run_binary(candidate_exe))
            a_sessions.append(run_binary(baseline_exe))
        print(f"session {session + 1}/{args.sessions} complete", file=sys.stderr)

    checksum = a_sessions[0]["checksum"]
    if any(s["checksum"] != checksum for s in a_sessions + b_sessions):
        raise SystemExit("checksum mismatch between benchmark sessions")
    keys = sorted(a_sessions[0]["metrics"])
    if any(sorted(s["metrics"]) != keys for s in a_sessions + b_sessions):
        raise SystemExit("metric set differs between sessions")

    rows = []
    for key in keys:
        a_series = [s["metrics"][key] for s in a_sessions]
        b_series = [s["metrics"][key] for s in b_sessions]
        deltas = [b - a for a, b in zip(a_series, b_series)]
        a_median = statistics.median(a_series)
        b_median = statistics.median(b_series)
        row = {
            "metric": key,
            "a": {
                "median": a_median,
                "min": min(a_series),
                "max": max(a_series),
                "samples": a_series,
            },
            "b": {
                "median": b_median,
                "min": min(b_series),
                "max": max(b_series),
                "samples": b_series,
            },
            "a_wins": sum(1 for delta in deltas if delta < 0),
            "b_wins": sum(1 for delta in deltas if delta > 0),
            "paired_delta": {
                "median": statistics.median(deltas),
                "min": min(deltas),
                "max": max(deltas),
            },
        }
        if a_median != 0:
            row["ratio"] = b_median / a_median
            row["paired_ratio"] = statistics.median(
                [b / a for a, b in zip(a_series, b_series) if a != 0]
            )
        rows.append(row)

    print()
    header = (
        f"{'metric (ns/op)':36s} {'A med':>10s} {'A range':>20s} "
        f"{'B med':>10s} {'B range':>20s} {'B/A':>6s} {'A/B wins':>9s}"
    )
    print(header)
    for row in rows:
        a, b = row["a"], row["b"]
        ratio = f"{row['ratio']:.3f}" if "ratio" in row else "-"
        print(
            f"{row['metric']:36s} {a['median']:10.2f} "
            f"{a['min']:9.2f}..{a['max']:<9.2f} "
            f"{b['median']:10.2f} {b['min']:9.2f}..{b['max']:<9.2f} "
            f"{ratio:>6s} {row['a_wins']:>4d}/{row['b_wins']:<4d}"
        )

    result = {
        "generated_at": dt.datetime.now(dt.timezone.utc).isoformat(),
        "benchmark": "benchmarks/runtime_concurrency/runtime_benchmark.cpp",
        "source_sha256": sha256(SOURCE),
        "method": (
            "paired A/B alternation; each session compiles nothing and runs "
            "the two prebuilt binaries in alternating order (A,B then B,A); "
            "median/range over sessions; internal metrics in ns per operation"
        ),
        "sessions": args.sessions,
        "checksum": checksum,
        "host": describe_history(),
        "toolchain": {
            key: load_toolchain().get(key)
            for key in ("llvmVersion", "msvcToolset", "sdkVersion")
            if load_toolchain().get(key)
        },
        "a": {
            "label": args.baseline_rev or "baseline",
            "library": str(baseline_lib),
            "library_sha256": sha256(baseline_lib),
        },
        "b": {
            "label": args.candidate_rev or "candidate",
            "library": str(candidate_lib),
            "library_sha256": sha256(candidate_lib),
        },
        "results": rows,
    }
    out = pathlib.Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"\nwrote {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
