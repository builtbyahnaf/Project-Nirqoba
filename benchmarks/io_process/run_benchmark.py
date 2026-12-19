#!/usr/bin/env python3
"""Run the standard-I/O and process benchmark and record its measurements.

The benchmark program is compiled once, then run in three modes:
- io-write: stdout is redirected to a file; metrics are written to stderr.
- io-stderr: stderr is redirected to a file; metrics are written to stdout.
- process: metrics are written to stdout; child modes are invoked by the program.

Usage:
  python benchmarks/io_process/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe] [--out results.json]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]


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


def run_mode(exe: Path, mode: str, redirect_stdout: bool, temp_dir: Path) -> tuple[int, str]:
    stdout_target = (temp_dir / f"{mode}.stdout.bin").open("wb") if redirect_stdout else subprocess.PIPE
    stderr_target = subprocess.PIPE if redirect_stdout else (temp_dir / f"{mode}.stderr.bin").open("wb")
    try:
        completed = subprocess.run(
            [str(exe), mode],
            cwd=str(temp_dir),
            stdout=stdout_target,
            stderr=stderr_target,
        )
    finally:
        if redirect_stdout:
            stdout_target.close()
            stderr_target_stream = completed.stderr
            metric_bytes = stderr_target_stream
        else:
            stderr_target.close()
            metric_bytes = completed.stdout
    if completed.returncode != 0:
        raise RuntimeError(f"benchmark mode {mode!r} exited with {completed.returncode}")
    return completed.returncode, metric_bytes.decode("utf-8", errors="replace")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--compiler",
        default=str(REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"),
    )
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    args = parser.parse_args()

    compiler = Path(args.compiler)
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
        for mode, redirect_stdout in (("io-write", True), ("io-stderr", False), ("process", False)):
            _, text = run_mode(exe, mode, redirect_stdout, temp_dir)
            metrics.update(parse_metrics(text))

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
