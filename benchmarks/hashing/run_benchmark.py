#!/usr/bin/env python3
"""Run the V2 Micro-Phase 3 hashing benchmark and record measurements.

Usage:
  python benchmarks/hashing/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe]
"""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import os
import platform
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]

SMALL_BYTES = 64
MEDIUM_BYTES = 65536
LARGE_BYTES = 1048576
CHUNK_BYTES = 4096
CHUNK_COUNT = 256
SMALL_ROUNDS = 1000
MEDIUM_ROUNDS = 16
LARGE_ROUNDS = 4
INCREMENTAL_ROUNDS = 2
FILE_ROUNDS = 4


def pattern(count: int) -> bytes:
    return bytes((index * 37 + 11) % 256 for index in range(count))


def parse_metrics(lines: list[str]) -> dict[str, int | str]:
    metrics: dict[str, int | str] = {}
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
            value: int | str = int(value_text)
        except ValueError:
            value = value_text
        metrics[name] = value
        index += 2
    return metrics


def require_int(metrics: dict[str, int | str], key: str) -> int:
    value = metrics.get(key)
    if not isinstance(value, int):
        raise RuntimeError(f"metric {key!r} is missing or not an integer: {value!r}")
    return value


def throughput_mib_s(total_bytes: int, elapsed_us: int) -> float:
    if elapsed_us <= 0:
        return 0.0
    return round(total_bytes / (elapsed_us / 1_000_000.0) / 1048576.0, 3)


def latency_us(elapsed_us: int, operations: int) -> float:
    if operations <= 0:
        return 0.0
    return round(elapsed_us / float(operations), 3)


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
    parser.add_argument("--configuration", default="RelWithDebInfo")
    args = parser.parse_args()

    compiler = Path(args.compiler).resolve()
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="nrq_hashbench_") as out_dir:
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
            "-O2",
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

    required_ints = [
        "small_bytes",
        "medium_bytes",
        "large_bytes",
        "chunk_bytes",
        "chunk_count",
        "incremental_bytes",
        "small_iterations",
        "medium_iterations",
        "large_iterations",
        "incremental_iterations",
        "file_iterations",
        "sha256_small_us",
        "sha256_small_checksum",
        "sha512_small_us",
        "sha512_small_checksum",
        "sha256_medium_us",
        "sha256_medium_checksum",
        "sha512_medium_us",
        "sha512_medium_checksum",
        "sha256_large_us",
        "sha256_large_checksum",
        "sha512_large_us",
        "sha512_large_checksum",
        "sha256_incremental_us",
        "sha256_incremental_checksum",
        "sha512_incremental_us",
        "sha512_incremental_checksum",
        "sha256_file_4k_us",
        "sha256_file_4k_checksum",
        "sha256_file_16k_us",
        "sha256_file_16k_checksum",
        "sha256_file_64k_us",
        "sha256_file_64k_checksum",
        "sha512_file_4k_us",
        "sha512_file_4k_checksum",
        "sha512_file_64k_us",
        "sha512_file_64k_checksum",
        "temp_file_removed",
    ]
    parsed = {key: require_int(metrics, key) for key in required_ints}

    if parsed["small_bytes"] != SMALL_BYTES or parsed["medium_bytes"] != MEDIUM_BYTES:
        print("benchmark input size mismatch", file=sys.stderr)
        return 1
    if parsed["large_bytes"] != LARGE_BYTES or parsed["chunk_bytes"] != CHUNK_BYTES:
        print("benchmark input size mismatch", file=sys.stderr)
        return 1
    if parsed["chunk_count"] != CHUNK_COUNT:
        print("benchmark chunk count mismatch", file=sys.stderr)
        return 1
    if parsed["incremental_bytes"] != CHUNK_BYTES * CHUNK_COUNT:
        print("benchmark incremental byte count mismatch", file=sys.stderr)
        return 1
    if parsed["small_iterations"] != SMALL_ROUNDS or parsed["medium_iterations"] != MEDIUM_ROUNDS:
        print("benchmark iteration count mismatch", file=sys.stderr)
        return 1
    if parsed["large_iterations"] != LARGE_ROUNDS:
        print("benchmark iteration count mismatch", file=sys.stderr)
        return 1
    if parsed["incremental_iterations"] != INCREMENTAL_ROUNDS:
        print("benchmark incremental iteration count mismatch", file=sys.stderr)
        return 1
    if parsed["file_iterations"] != FILE_ROUNDS:
        print("benchmark file iteration count mismatch", file=sys.stderr)
        return 1
    if parsed["temp_file_removed"] != 1:
        print("benchmark temporary file was not removed", file=sys.stderr)
        return 1

    expected_checksums = {
        "sha256_small_checksum": SMALL_ROUNDS * 32,
        "sha512_small_checksum": SMALL_ROUNDS * 64,
        "sha256_medium_checksum": MEDIUM_ROUNDS * 32,
        "sha512_medium_checksum": MEDIUM_ROUNDS * 64,
        "sha256_large_checksum": LARGE_ROUNDS * 32,
        "sha512_large_checksum": LARGE_ROUNDS * 64,
        "sha256_incremental_checksum": INCREMENTAL_ROUNDS * 32,
        "sha512_incremental_checksum": INCREMENTAL_ROUNDS * 64,
        "sha256_file_4k_checksum": FILE_ROUNDS * 32,
        "sha256_file_16k_checksum": FILE_ROUNDS * 32,
        "sha256_file_64k_checksum": FILE_ROUNDS * 32,
        "sha512_file_4k_checksum": FILE_ROUNDS * 64,
        "sha512_file_64k_checksum": FILE_ROUNDS * 64,
    }
    for key, expected in expected_checksums.items():
        if parsed[key] != expected:
            print(f"benchmark checksum mismatch for {key}: {parsed[key]} != {expected}", file=sys.stderr)
            return 1

    large_input = pattern(LARGE_BYTES)
    chunked_input = pattern(CHUNK_BYTES) * CHUNK_COUNT
    expected_digests = {
        "sha256_large_digest": hashlib.sha256(large_input).hexdigest(),
        "sha512_large_digest": hashlib.sha512(large_input).hexdigest(),
        "sha256_incremental_digest": hashlib.sha256(chunked_input).hexdigest(),
        "sha512_incremental_digest": hashlib.sha512(chunked_input).hexdigest(),
    }
    for key, expected in expected_digests.items():
        actual = metrics.get(key)
        if actual != expected:
            print(f"benchmark digest mismatch for {key}: {actual!r} != {expected!r}", file=sys.stderr)
            return 1

    timings = {
        "sha256_small_us": parsed["sha256_small_us"],
        "sha512_small_us": parsed["sha512_small_us"],
        "sha256_medium_us": parsed["sha256_medium_us"],
        "sha512_medium_us": parsed["sha512_medium_us"],
        "sha256_large_us": parsed["sha256_large_us"],
        "sha512_large_us": parsed["sha512_large_us"],
        "sha256_incremental_us": parsed["sha256_incremental_us"],
        "sha512_incremental_us": parsed["sha512_incremental_us"],
        "sha256_file_4k_us": parsed["sha256_file_4k_us"],
        "sha256_file_16k_us": parsed["sha256_file_16k_us"],
        "sha256_file_64k_us": parsed["sha256_file_64k_us"],
        "sha512_file_4k_us": parsed["sha512_file_4k_us"],
        "sha512_file_64k_us": parsed["sha512_file_64k_us"],
    }

    throughput = {
        "sha256_small_mib_s": throughput_mib_s(SMALL_BYTES * SMALL_ROUNDS, parsed["sha256_small_us"]),
        "sha512_small_mib_s": throughput_mib_s(SMALL_BYTES * SMALL_ROUNDS, parsed["sha512_small_us"]),
        "sha256_medium_mib_s": throughput_mib_s(MEDIUM_BYTES * MEDIUM_ROUNDS, parsed["sha256_medium_us"]),
        "sha512_medium_mib_s": throughput_mib_s(MEDIUM_BYTES * MEDIUM_ROUNDS, parsed["sha512_medium_us"]),
        "sha256_large_mib_s": throughput_mib_s(LARGE_BYTES * LARGE_ROUNDS, parsed["sha256_large_us"]),
        "sha512_large_mib_s": throughput_mib_s(LARGE_BYTES * LARGE_ROUNDS, parsed["sha512_large_us"]),
        "sha256_incremental_mib_s": throughput_mib_s(
            CHUNK_BYTES * CHUNK_COUNT * INCREMENTAL_ROUNDS,
            parsed["sha256_incremental_us"],
        ),
        "sha512_incremental_mib_s": throughput_mib_s(
            CHUNK_BYTES * CHUNK_COUNT * INCREMENTAL_ROUNDS,
            parsed["sha512_incremental_us"],
        ),
        "sha256_file_4k_mib_s": throughput_mib_s(LARGE_BYTES * FILE_ROUNDS, parsed["sha256_file_4k_us"]),
        "sha256_file_16k_mib_s": throughput_mib_s(LARGE_BYTES * FILE_ROUNDS, parsed["sha256_file_16k_us"]),
        "sha256_file_64k_mib_s": throughput_mib_s(LARGE_BYTES * FILE_ROUNDS, parsed["sha256_file_64k_us"]),
        "sha512_file_4k_mib_s": throughput_mib_s(LARGE_BYTES * FILE_ROUNDS, parsed["sha512_file_4k_us"]),
        "sha512_file_64k_mib_s": throughput_mib_s(LARGE_BYTES * FILE_ROUNDS, parsed["sha512_file_64k_us"]),
    }
    latency = {
        "sha256_small_us_per_hash": latency_us(parsed["sha256_small_us"], SMALL_ROUNDS),
        "sha512_small_us_per_hash": latency_us(parsed["sha512_small_us"], SMALL_ROUNDS),
        "sha256_medium_us_per_hash": latency_us(parsed["sha256_medium_us"], MEDIUM_ROUNDS),
        "sha512_medium_us_per_hash": latency_us(parsed["sha512_medium_us"], MEDIUM_ROUNDS),
        "sha256_large_us_per_hash": latency_us(parsed["sha256_large_us"], LARGE_ROUNDS),
        "sha512_large_us_per_hash": latency_us(parsed["sha512_large_us"], LARGE_ROUNDS),
        "sha256_file_4k_us_per_hash": latency_us(parsed["sha256_file_4k_us"], FILE_ROUNDS),
        "sha256_file_16k_us_per_hash": latency_us(parsed["sha256_file_16k_us"], FILE_ROUNDS),
        "sha256_file_64k_us_per_hash": latency_us(parsed["sha256_file_64k_us"], FILE_ROUNDS),
        "sha512_file_4k_us_per_hash": latency_us(parsed["sha512_file_4k_us"], FILE_ROUNDS),
        "sha512_file_64k_us_per_hash": latency_us(parsed["sha512_file_64k_us"], FILE_ROUNDS),
    }
    # File timings include open, read, copy into chunk lists and close. Subtract
    # the in-memory one-shot large-input latency to isolate that filesystem and
    # streaming overhead for the same 1 MiB payload and iteration count.
    mem256 = latency["sha256_large_us_per_hash"]
    mem512 = latency["sha512_large_us_per_hash"]
    file_overhead = {
        "sha256_file_4k_us_overhead": round(latency["sha256_file_4k_us_per_hash"] - mem256, 3),
        "sha256_file_16k_us_overhead": round(latency["sha256_file_16k_us_per_hash"] - mem256, 3),
        "sha256_file_64k_us_overhead": round(latency["sha256_file_64k_us_per_hash"] - mem256, 3),
        "sha512_file_4k_us_overhead": round(latency["sha512_file_4k_us_per_hash"] - mem512, 3),
        "sha512_file_64k_us_overhead": round(latency["sha512_file_64k_us_per_hash"] - mem512, 3),
    }

    version = ""
    version_proc = subprocess.run(
        [str(compiler), "--version"],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if version_proc.returncode == 0:
        version = version_proc.stdout.splitlines()[0].strip() if version_proc.stdout else ""

    result = {
        "name": "hashing",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler": str(compiler.relative_to(REPO)).replace("\\", "/"),
        "compiler_version": version,
        "configuration": args.configuration,
        "compile_flags": ["-O2"],
        "platform": sys.platform,
        "hardware": {
            "machine": platform.machine(),
            "processor": platform.processor(),
            "processor_identifier": os.environ.get("PROCESSOR_IDENTIFIER", ""),
            "logical_cpus": os.cpu_count(),
        },
        "workload": {
            "pattern": "byte[i] = (i * 37 + 11) % 256",
            "small_bytes": SMALL_BYTES,
            "medium_bytes": MEDIUM_BYTES,
            "large_bytes": LARGE_BYTES,
            "small_iterations": SMALL_ROUNDS,
            "medium_iterations": MEDIUM_ROUNDS,
            "large_iterations": LARGE_ROUNDS,
            "incremental_chunk_bytes": CHUNK_BYTES,
            "incremental_chunks": CHUNK_COUNT,
            "incremental_iterations": INCREMENTAL_ROUNDS,
            "file_buffer_sizes": [4096, 16384, 65536],
            "file_iterations": FILE_ROUNDS,
        },
        "timings_us": timings,
        "throughput_mib_s": throughput,
        "latency_us_per_hash": latency,
        "filesystem_overhead_us_per_hash": file_overhead,
        "digests": expected_digests,
        "metrics": parsed,
    }
    Path(args.out).write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(json.dumps({
        "timings_us": timings,
        "throughput_mib_s": throughput,
        "latency_us_per_hash": latency,
        "filesystem_overhead_us_per_hash": file_overhead,
    }, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
