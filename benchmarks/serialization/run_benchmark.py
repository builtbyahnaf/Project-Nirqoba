#!/usr/bin/env python3
"""Run the TOML/JSON serialization benchmark and record measurements.

Usage:
  python benchmarks/serialization/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe]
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

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="nrq_serbench_") as out_dir:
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
    metrics = parse_metrics(lines)
    required_ok = [
        "json_parse_ok",
        "toml_parse_ok",
    ]
    for key in required_ok:
        if metrics.get(key) != 1:
            print(f"benchmark phase failed: {key}", file=sys.stderr)
            return 1
    for key in ("json_nested_parse_error", "json_numeric_parse_error",
                "json_strings_parse_error", "json_config_parse_error",
                "toml_nested_parse_error", "toml_numeric_parse_error",
                "toml_strings_parse_error", "toml_manifest_parse_error"):
        if metrics.get(key, 0) != 0:
            print(f"benchmark phase failed: {key}", file=sys.stderr)
            return 1

    result = {
        "name": "serialization",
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
