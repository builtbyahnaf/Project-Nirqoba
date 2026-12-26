#!/usr/bin/env python3
"""Run the native input benchmark and record its measurements.

Usage:
  python benchmarks/input/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import platform
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]


def parse_metrics(lines: list[str]) -> dict[str, int]:
    metrics: dict[str, int] = {}
    index = 0
    while index < len(lines):
        name = lines[index].strip()
        if not name or name == "benchmark_done":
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


def require(metrics: dict[str, int], key: str, expected: int) -> int:
    value = metrics.get(key)
    if value != expected:
        raise RuntimeError(f"expected {key} == {expected}, got {value!r}")
    return value


def positive(metrics: dict[str, int], key: str) -> int:
    value = metrics.get(key)
    if value is None or value <= 0:
        raise RuntimeError(f"metric {key!r} must be positive, got {value!r}")
    return value


def per_unit(total_ns: int, count: int) -> float:
    return round(total_ns / count, 2)


def derive(metrics: dict[str, int]) -> dict[str, float]:
    derived: dict[str, float] = {
        "terminal_feed_ns_per_event": per_unit(
            metrics["terminal_feed_drain_ns"], metrics["terminal_feed_events"]
        ),
        "terminal_read_ns_per_event": per_unit(
            metrics["terminal_read_feed_and_drain_ns"], metrics["terminal_read_events"]
        ),
        "roundtrip_avg_ns": per_unit(metrics["roundtrip_ns"], metrics["roundtrip_iterations"]),
        "overflow_feed_ns_per_byte": per_unit(
            metrics["overflow_feed_ns"], metrics["overflow_generated"]
        ),
        "lifecycle_avg_ns": per_unit(
            metrics["lifecycle_ns"], metrics["lifecycle_iterations"]
        ),
    }
    if metrics.get("window_events", 0) > 0:
        derived["window_ns_per_event"] = per_unit(
            metrics["window_decode_drain_ns"], metrics["window_events"]
        )
    else:
        derived["window_ns_per_event"] = 0.0
    return derived


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--compiler",
        default=str(REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"),
    )
    parser.add_argument(
        "--out",
        default=str(ROOT / "results.json"),
    )
    args = parser.parse_args()

    compiler = Path(args.compiler)
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="nrq_inputbench_") as out_dir:
        command = [
            str(compiler),
            "run",
            str(ROOT / "main.nrqba"),
            "--module-path",
            str(REPO / "lib" / "std"),
            "--module-path",
            str(REPO / "lib" / "std" / "collections"),
            "--out-dir",
            out_dir,
        ]
        completed = subprocess.run(
            command,
            cwd=str(REPO),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
        )
    if completed.returncode != 0:
        print(completed.stdout)
        print(completed.stderr, file=sys.stderr)
        print(f"benchmark failed with exit code {completed.returncode}", file=sys.stderr)
        return completed.returncode

    lines = completed.stdout.replace("\r\n", "\n").split("\n")
    if "benchmark_done" not in [line.strip() for line in lines]:
        print("benchmark output did not end with benchmark_done", file=sys.stderr)
        return 1
    metrics = parse_metrics(lines)

    try:
        # Layout and queue invariants.
        require(metrics, "event_bytes", 80)
        require(metrics, "queue_capacity", 1024)
        require(metrics, "queue_bytes_per_source", 80 * 1024)
        # Correctness and lifecycle invariants.
        require(metrics, "roundtrip_ok", 1)
        require(metrics, "lifecycle_ok", 1)
        require(metrics, "cleanup_live_after", 0)
        # No phase may silently drop events: every drop must come from the
        # dedicated full-queue overflow phase.
        require(metrics, "terminal_feed_overflow", 0)
        require(metrics, "terminal_read_overflow", 0)
        require(metrics, "window_overflow", 0)
        require(metrics, "window_available", 1 if sys.platform == "win32" else 0)
        for key in (
            "terminal_feed_events",
            "terminal_read_events",
            "roundtrip_iterations",
            "overflow_generated",
            "lifecycle_iterations",
        ):
            positive(metrics, key)
        if metrics.get("window_available", 0) == 1:
            positive(metrics, "window_events")
    except RuntimeError as exc:
        print(str(exc), file=sys.stderr)
        return 1

    result = {
        "name": "input",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler": str(compiler.relative_to(REPO)).replace("\\", "/"),
        "platform": sys.platform,
        "machine": platform.machine(),
        "metrics": metrics,
        "derived_metrics": derive(metrics),
    }
    Path(args.out).write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
