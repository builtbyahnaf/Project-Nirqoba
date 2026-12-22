#!/usr/bin/env python3
"""Run the standard-I/O and process benchmark and record its measurements.

The benchmark program is compiled once, then run in six modes:
- io-write: stdout is redirected to a file; metrics are written to stderr.
- io-stderr: stderr is redirected to a file; metrics are written to stdout.
- process: metrics are written to stdout; child modes are invoked by the program.
- capture-memory: 6 repeated run() captures of 2 MiB per stream; the runner
  records the peak working set of the benchmark process.
- stream-memory: 6 repeated bounded stdio_stream() reads of 2 MiB per stream;
  the runner records the peak working set of the benchmark process.
- file-memory: 6 repeated output-file redirects of 2 MiB per stream; the runner
  records the peak working set of the benchmark process.

Usage:
  python benchmarks/io_process/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe] [--out results.json]
"""

from __future__ import annotations

import argparse
import ctypes
import datetime as dt
import json
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]

PEAK_METRIC_NAMES = {
    "capture-memory": "process_capture_memory_peak_working_set_bytes",
    "stream-memory": "process_stream_memory_peak_working_set_bytes",
    "file-memory": "process_file_memory_peak_working_set_bytes",
}

PROCESS_QUERY_LIMITED_INFORMATION = 0x1000


class _ProcessMemoryCounters(ctypes.Structure):
    _fields_ = [
        ("cb", ctypes.c_uint32),
        ("PageFaultCount", ctypes.c_uint32),
        ("PeakWorkingSetSize", ctypes.c_size_t),
        ("WorkingSetSize", ctypes.c_size_t),
        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPagedPoolUsage", ctypes.c_size_t),
        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
        ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
        ("PagefileUsage", ctypes.c_size_t),
        ("PeakPagefileUsage", ctypes.c_size_t),
    ]


def open_process_query_handle(pid: int):
    """Open a limited query handle for peak-memory inspection on Windows."""
    if sys.platform != "win32":
        return None
    kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel32.OpenProcess.argtypes = [ctypes.c_uint32, ctypes.c_int, ctypes.c_uint32]
    kernel32.OpenProcess.restype = ctypes.c_void_p
    handle = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid)
    return handle or None


def read_peak_working_set(handle) -> int | None:
    if not handle or sys.platform != "win32":
        return None
    psapi = ctypes.WinDLL("psapi", use_last_error=True)
    psapi.GetProcessMemoryInfo.argtypes = [
        ctypes.c_void_p,
        ctypes.c_void_p,
        ctypes.c_uint32,
    ]
    psapi.GetProcessMemoryInfo.restype = ctypes.c_int
    counters = _ProcessMemoryCounters()
    counters.cb = ctypes.sizeof(counters)
    ok = psapi.GetProcessMemoryInfo(
        handle, ctypes.byref(counters), ctypes.sizeof(counters)
    )
    if not ok:
        return None
    return int(counters.PeakWorkingSetSize)


def close_process_handle(handle) -> None:
    if handle and sys.platform == "win32":
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.CloseHandle.argtypes = [ctypes.c_void_p]
        kernel32.CloseHandle(handle)


def parse_metrics(text: str) -> dict[str, int]:
    lines = text.replace("\r\n", "\n").split("\n")
    metrics: dict[str, int] = {}
    index = 0
    while index < len(lines):
        name = lines[index].strip()
        if not name:
            index += 1
            continue
        if index + 1 >= len(lines):
            raise RuntimeError(f"missing value for metric {name!r}")
        value_text = lines[index + 1].strip()
        try:
            value = int(value_text)
        except ValueError as exc:
            raise RuntimeError(f"non-integer value for {name!r}: {value_text!r}") from exc
        metrics[name] = value
        index += 2
    return metrics


def run_mode(
    exe: Path,
    mode: str,
    redirect_stdout: bool,
    temp_dir: Path,
    measure_peak: bool = False,
) -> tuple[int, str, int | None]:
    stdout_file = None
    stderr_file = None
    if redirect_stdout:
        stdout_file = (temp_dir / f"{mode}.stdout.bin").open("wb")
        stdout_target = stdout_file
        stderr_target = subprocess.PIPE
    else:
        stderr_file = (temp_dir / f"{mode}.stderr.bin").open("wb")
        stdout_target = subprocess.PIPE
        stderr_target = stderr_file
    proc = None
    handle = None
    peak = None
    try:
        proc = subprocess.Popen(
            [str(exe), mode],
            cwd=str(temp_dir),
            stdout=stdout_target,
            stderr=stderr_target,
        )
        if measure_peak:
            handle = open_process_query_handle(proc.pid)
        out_bytes, err_bytes = proc.communicate()
        if measure_peak:
            peak = read_peak_working_set(handle)
    finally:
        close_process_handle(handle)
        if stdout_file is not None:
            stdout_file.close()
        if stderr_file is not None:
            stderr_file.close()
    if proc is None or proc.returncode != 0:
        code = proc.returncode if proc is not None else "unknown"
        raise RuntimeError(f"benchmark mode {mode!r} exited with {code}")
    metric_bytes = err_bytes if redirect_stdout else out_bytes
    return proc.returncode, (metric_bytes or b"").decode("utf-8", errors="replace"), peak


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--compiler",
        default=str(REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"),
    )
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    args = parser.parse_args()

    compiler = Path(args.compiler)
    if not compiler.is_absolute():
        compiler = (Path.cwd() / compiler).resolve()
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="nrq_ioproc_bench_") as temp_name:
        temp_dir = Path(temp_name)
        build_dir = temp_dir / "build"
        completed = subprocess.run(
            [
                str(compiler),
                "build",
                str(ROOT / "main.nrqba"),
                "--module-path",
                str(REPO / "lib" / "std"),
                "--module-path",
                str(REPO / "lib" / "std" / "collections"),
                "--out-dir",
                str(build_dir),
            ],
            cwd=str(REPO),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
        if completed.returncode != 0:
            print(completed.stdout)
            print(completed.stderr, file=sys.stderr)
            print(f"benchmark build failed with exit code {completed.returncode}", file=sys.stderr)
            return completed.returncode
        exe = build_dir / ("main.exe" if sys.platform == "win32" else "main")
        if not exe.exists():
            candidates = [p for p in build_dir.iterdir() if p.suffix in ("", ".exe")]
            if not candidates:
                print("benchmark executable not found", file=sys.stderr)
                return 1
            exe = candidates[0]

        metrics: dict[str, int] = {}
        mode_specs = (
            ("io-write", True, False),
            ("io-stderr", False, False),
            ("process", False, False),
            ("capture-memory", False, True),
            ("stream-memory", False, True),
            ("file-memory", False, True),
        )
        for mode, redirect_stdout, measure_peak in mode_specs:
            _, text, peak = run_mode(
                exe, mode, redirect_stdout, temp_dir, measure_peak=measure_peak
            )
            metrics.update(parse_metrics(text))
            if peak is not None and mode in PEAK_METRIC_NAMES:
                metrics[PEAK_METRIC_NAMES[mode]] = peak

        expected_flags = [
            "io_stdout_small_ok",
            "io_stdout_large_ok",
            "io_stdout_repeat_ok",
            "io_stderr_small_ok",
            "io_stderr_large_ok",
            "io_stderr_repeat_ok",
            "process_startup_ok",
            "process_capture_small_ok",
            "process_capture_large_ok",
            "process_capture_memory_ok",
            "process_stream_memory_ok",
            "process_file_memory_ok",
        ]
        for flag in expected_flags:
            if metrics.get(flag) != 1:
                print(f"benchmark check failed: {flag}={metrics.get(flag)}", file=sys.stderr)
                return 1
        if metrics.get("io_stdout_large_bytes") != 256 * 65536:
            print("stdout byte-count mismatch", file=sys.stderr)
            return 1
        if metrics.get("io_stderr_large_bytes") != 256 * 65536:
            print("stderr byte-count mismatch", file=sys.stderr)
            return 1
        memory_bytes = 6 * 32 * 65536
        for prefix in (
            "process_capture_memory",
            "process_stream_memory",
            "process_file_memory",
        ):
            for suffix in ("stdout_bytes", "stderr_bytes"):
                if metrics.get(f"{prefix}_{suffix}") != memory_bytes:
                    print(f"{prefix}_{suffix} byte-count mismatch", file=sys.stderr)
                    return 1
        if sys.platform == "win32":
            for mode, name in PEAK_METRIC_NAMES.items():
                if metrics.get(name, 0) <= 0:
                    print(f"missing peak working-set measurement for {mode}", file=sys.stderr)
                    return 1

        result = {
            "name": "io_process",
            "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
            "compiler": str(compiler.relative_to(REPO)).replace("\\", "/"),
            "platform": sys.platform,
            "metrics": metrics,
        }
        Path(args.out).write_text(
            json.dumps(result, indent=2, ensure_ascii=False) + "\n",
            encoding="utf-8",
            newline="\n",
        )
        print(json.dumps(metrics, indent=2))
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
