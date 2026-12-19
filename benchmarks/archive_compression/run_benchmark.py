#!/usr/bin/env python3
"""Run the Phase 4 archive/compression benchmark and record measurements.

Usage:
  python benchmarks/archive_compression/run_benchmark.py \
      [--compiler build/msvc-dev/bin/nirqoba.exe]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import platform
import statistics
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]

PHRASE = b"nirqoba archive compression payload block "
PAYLOAD_BYTES = 65536
DEFLATE_ROUNDS = 20
INFLATE_ROUNDS = 20
CRC_ROUNDS = 50
GZIP_ROUNDS = 10
ZIP_CREATE_ROUNDS = 5
ZIP_PARSE_ROUNDS = 10
ZIP_EXTRACT_ROUNDS = 3
TAR_CREATE_ROUNDS = 10
TAR_PARSE_ROUNDS = 20
TAR_EXTRACT_ROUNDS = 5
STREAM_ROUNDS = 3
SMALL_PAYLOAD_BYTES = 4096
DIRECTORY_ROUNDS = 2
DIRECTORY_FILES = 4
IMPORT_MODULES = 24
IMPORT_FUNCTIONS = 3
IMPORT_REPS = 5


def payload() -> bytes:
    return (PHRASE * ((PAYLOAD_BYTES + len(PHRASE) - 1) // len(PHRASE)))[:PAYLOAD_BYTES]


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


def write_import_sources(directory: Path) -> None:
    for module in range(IMPORT_MODULES):
        lines = [f"module gen_mod_{module};", ""]
        for function in range(IMPORT_FUNCTIONS):
            lines.append(
                f"public int function gen_mod_{module}_op_{function}(int value) {{ "
                f"return value + {(module * 7 + function + 1)}; }}"
            )
        (directory / f"gen_mod_{module}.nrqba").write_text("\n".join(lines) + "\n", encoding="utf-8")

    unqualified = [f"import gen_mod_{module};" for module in range(IMPORT_MODULES)]
    unqualified.append("int function main() {")
    unqualified.append("    var int total = 0;")
    for module in range(IMPORT_MODULES):
        for function in range(IMPORT_FUNCTIONS):
            unqualified.append(f"    total = total + gen_mod_{module}_op_{function}(total);")
    unqualified.append("    return total;")
    unqualified.append("}")
    (directory / "unqualified_main.nrqba").write_text("\n".join(unqualified) + "\n", encoding="utf-8")

    qualified = [f"import gen_mod_{module} as m{module};" for module in range(IMPORT_MODULES)]
    qualified.append("int function main() {")
    qualified.append("    var int total = 0;")
    for module in range(IMPORT_MODULES):
        for function in range(IMPORT_FUNCTIONS):
            qualified.append(
                f"    total = total + m{module}.gen_mod_{module}_op_{function}(total);"
            )
    qualified.append("    return total;")
    qualified.append("}")
    (directory / "qualified_main.nrqba").write_text("\n".join(qualified) + "\n", encoding="utf-8")


def measure_import_compile(compiler: Path, temp_dir: Path) -> dict[str, object]:
    write_import_sources(temp_dir)
    timings: dict[str, list[float]] = {}
    for label, source in (
        ("unqualified", temp_dir / "unqualified_main.nrqba"),
        ("qualified", temp_dir / "qualified_main.nrqba"),
    ):
        samples: list[float] = []
        for _ in range(IMPORT_REPS):
            started = time.perf_counter()
            completed = subprocess.run(
                [
                    str(compiler),
                    "check",
                    str(source),
                    "--module-path",
                    str(temp_dir),
                ],
                cwd=str(REPO),
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            elapsed_ms = (time.perf_counter() - started) * 1000.0
            if completed.returncode != 0:
                raise RuntimeError(
                    f"import compile benchmark failed ({label}):\n"
                    f"{completed.stdout}\n{completed.stderr}"
                )
            samples.append(elapsed_ms)
        timings[label] = samples
    unqualified_median = statistics.median(timings["unqualified"])
    qualified_median = statistics.median(timings["qualified"])
    return {
        "modules": IMPORT_MODULES,
        "functions_per_module": IMPORT_FUNCTIONS,
        "repetitions": IMPORT_REPS,
        "unqualified_samples_ms": [round(value, 3) for value in timings["unqualified"]],
        "qualified_samples_ms": [round(value, 3) for value in timings["qualified"]],
        "unqualified_median_ms": round(unqualified_median, 3),
        "qualified_median_ms": round(qualified_median, 3),
        "unqualified_min_ms": round(min(timings["unqualified"]), 3),
        "qualified_min_ms": round(min(timings["qualified"]), 3),
        "overhead_ms": round(unqualified_median - qualified_median, 3),
        "ratio": round(unqualified_median / qualified_median, 3)
        if qualified_median > 0
        else 0.0,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--compiler",
        default=str(REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"),
    )
    parser.add_argument("--out", default=str(ROOT / "results.json"))
    parser.add_argument("--configuration", default="RelWithDebInfo")
    args = parser.parse_args()

    compiler = Path(args.compiler)
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1

    with tempfile.TemporaryDirectory(prefix="nrq_arcbench_") as out_dir:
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
            cwd=str(ROOT),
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
    expected_payload = payload()
    expected_crc = zlib.crc32(expected_payload)
    expected_small = payload()[:SMALL_PAYLOAD_BYTES]
    expected_small_crc = zlib.crc32(expected_small)

    expected_ints = {
        "payload_bytes": PAYLOAD_BYTES,
        "small_payload_bytes": SMALL_PAYLOAD_BYTES,
        "directory_rounds": DIRECTORY_ROUNDS,
        "small_payload_crc32": expected_small_crc,
        "deflate_rounds": DEFLATE_ROUNDS,
        "inflate_rounds": INFLATE_ROUNDS,
        "crc_rounds": CRC_ROUNDS,
        "gzip_rounds": GZIP_ROUNDS,
        "zip_create_rounds": ZIP_CREATE_ROUNDS,
        "zip_parse_rounds": ZIP_PARSE_ROUNDS,
        "zip_extract_rounds": ZIP_EXTRACT_ROUNDS,
        "tar_create_rounds": TAR_CREATE_ROUNDS,
        "tar_parse_rounds": TAR_PARSE_ROUNDS,
        "tar_extract_rounds": TAR_EXTRACT_ROUNDS,
        "stream_rounds": STREAM_ROUNDS,
        "payload_crc32": expected_crc,
        "stream_input_ok": 1,
        "stream_roundtrip_ok": 1,
    }
    parsed = {key: require_int(metrics, key) for key in expected_ints}
    for key, expected in expected_ints.items():
        if parsed[key] != expected:
            print(f"benchmark metric mismatch for {key}: {parsed[key]} != {expected}", file=sys.stderr)
            return 1

    def int_metrics(*keys: str) -> dict[str, int]:
        return {key: require_int(metrics, key) for key in keys}

    timings = int_metrics(
        "deflate_us",
        "inflate_us",
        "crc_us",
        "gzip_us",
        "gunzip_us",
        "zip_create_us",
        "zip_parse_us",
        "zip_extract_us",
        "tar_create_us",
        "tar_parse_us",
        "tar_extract_us",
        "gzip_file_4k_us",
        "gzip_file_64k_us",
        "gunzip_file_us",
        "small_deflate_us",
        "small_inflate_us",
        "small_gzip_us",
        "small_gunzip_us",
        "zip_directory_create_us",
        "zip_directory_extract_us",
    )
    checks = int_metrics(
        "deflate_checksum",
        "deflate_compressed_len",
        "inflate_checksum",
        "crc_checksum",
        "gzip_checksum",
        "gzip_compressed_len",
        "gunzip_checksum",
        "zip_create_checksum",
        "zip_size",
        "zip_parse_checksum",
        "zip_extract_checksum",
        "tar_create_checksum",
        "tar_size",
        "tar_parse_checksum",
        "tar_extract_checksum",
        "gzip_file_4k_checksum",
        "gzip_file_4k_size",
        "gzip_file_64k_checksum",
        "gzip_file_64k_size",
        "gunzip_file_checksum",
        "small_deflate_checksum",
        "small_deflate_compressed_len",
        "small_inflate_checksum",
        "small_gzip_checksum",
        "small_gzip_compressed_len",
        "small_gunzip_checksum",
        "zip_directory_create_checksum",
        "zip_directory_size",
        "zip_directory_extract_checksum",
    )
    deflate_len = checks["deflate_compressed_len"]
    gzip_len = checks["gzip_compressed_len"]
    small_deflate_len = checks["small_deflate_compressed_len"]
    small_gzip_len = checks["small_gzip_compressed_len"]
    checksum_expectations = {
        "deflate_checksum": deflate_len * DEFLATE_ROUNDS,
        "inflate_checksum": PAYLOAD_BYTES * INFLATE_ROUNDS,
        "crc_checksum": expected_crc * CRC_ROUNDS,
        "gzip_checksum": gzip_len * GZIP_ROUNDS,
        "gunzip_checksum": PAYLOAD_BYTES * GZIP_ROUNDS,
        "zip_create_checksum": checks["zip_size"] * ZIP_CREATE_ROUNDS,
        "zip_parse_checksum": PAYLOAD_BYTES * ZIP_PARSE_ROUNDS,
        "zip_extract_checksum": ZIP_EXTRACT_ROUNDS,
        "tar_create_checksum": checks["tar_size"] * TAR_CREATE_ROUNDS,
        "tar_parse_checksum": PAYLOAD_BYTES * TAR_PARSE_ROUNDS,
        "tar_extract_checksum": TAR_EXTRACT_ROUNDS,
        "gzip_file_4k_checksum": STREAM_ROUNDS,
        "gzip_file_64k_checksum": STREAM_ROUNDS,
        "gunzip_file_checksum": STREAM_ROUNDS,
        "small_deflate_checksum": small_deflate_len * DEFLATE_ROUNDS,
        "small_inflate_checksum": SMALL_PAYLOAD_BYTES * INFLATE_ROUNDS,
        "small_gzip_checksum": small_gzip_len * GZIP_ROUNDS,
        "small_gunzip_checksum": SMALL_PAYLOAD_BYTES * GZIP_ROUNDS,
        "zip_directory_create_checksum": checks["zip_directory_size"] * DIRECTORY_ROUNDS,
        "zip_directory_extract_checksum": DIRECTORY_ROUNDS,
    }
    for key, expected in checksum_expectations.items():
        if checks[key] != expected:
            print(f"benchmark checksum mismatch for {key}: {checks[key]} != {expected}", file=sys.stderr)
            return 1
    if deflate_len <= 0 or deflate_len >= PAYLOAD_BYTES:
        print(f"unexpected deflate compressed length: {deflate_len}", file=sys.stderr)
        return 1
    if gzip_len <= 0 or gzip_len >= PAYLOAD_BYTES:
        print(f"unexpected gzip compressed length: {gzip_len}", file=sys.stderr)
        return 1
    if checks["zip_size"] <= 0 or checks["zip_size"] >= PAYLOAD_BYTES + 2048:
        print(f"unexpected ZIP size: {checks['zip_size']}", file=sys.stderr)
        return 1
    if checks["tar_size"] <= PAYLOAD_BYTES:
        print(f"unexpected TAR size: {checks['tar_size']}", file=sys.stderr)
        return 1
    if checks["gzip_file_4k_size"] <= 0 or checks["gzip_file_64k_size"] <= 0:
        print("unexpected empty streaming GZIP output", file=sys.stderr)
        return 1
    if checks["gzip_file_4k_size"] < checks["gzip_file_64k_size"]:
        print("unexpected streaming GZIP member sizes", file=sys.stderr)
        return 1
    if small_deflate_len <= 0 or small_deflate_len >= SMALL_PAYLOAD_BYTES:
        print(f"unexpected small deflate compressed length: {small_deflate_len}", file=sys.stderr)
        return 1
    if small_gzip_len <= 0 or small_gzip_len >= SMALL_PAYLOAD_BYTES:
        print(f"unexpected small gzip compressed length: {small_gzip_len}", file=sys.stderr)
        return 1
    if checks["zip_directory_size"] <= 0 or checks["zip_directory_size"] >= DIRECTORY_FILES * SMALL_PAYLOAD_BYTES + 4096:
        print(f"unexpected ZIP directory archive size: {checks['zip_directory_size']}", file=sys.stderr)
        return 1

    derived = {
        "deflate_mib_s": throughput_mib_s(PAYLOAD_BYTES * DEFLATE_ROUNDS, timings["deflate_us"]),
        "inflate_mib_s": throughput_mib_s(PAYLOAD_BYTES * INFLATE_ROUNDS, timings["inflate_us"]),
        "crc32_mib_s": throughput_mib_s(PAYLOAD_BYTES * CRC_ROUNDS, timings["crc_us"]),
        "gzip_mib_s": throughput_mib_s(PAYLOAD_BYTES * GZIP_ROUNDS, timings["gzip_us"]),
        "gunzip_mib_s": throughput_mib_s(PAYLOAD_BYTES * GZIP_ROUNDS, timings["gunzip_us"]),
        "zip_create_mib_s": throughput_mib_s(PAYLOAD_BYTES * ZIP_CREATE_ROUNDS, timings["zip_create_us"]),
        "zip_parse_mib_s": throughput_mib_s(PAYLOAD_BYTES * ZIP_PARSE_ROUNDS, timings["zip_parse_us"]),
        "zip_extract_mib_s": throughput_mib_s(PAYLOAD_BYTES * ZIP_EXTRACT_ROUNDS, timings["zip_extract_us"]),
        "tar_create_mib_s": throughput_mib_s(PAYLOAD_BYTES * TAR_CREATE_ROUNDS, timings["tar_create_us"]),
        "tar_parse_mib_s": throughput_mib_s(PAYLOAD_BYTES * TAR_PARSE_ROUNDS, timings["tar_parse_us"]),
        "tar_extract_mib_s": throughput_mib_s(PAYLOAD_BYTES * TAR_EXTRACT_ROUNDS, timings["tar_extract_us"]),
        "gzip_file_4k_mib_s": throughput_mib_s(PAYLOAD_BYTES * STREAM_ROUNDS, timings["gzip_file_4k_us"]),
        "gzip_file_64k_mib_s": throughput_mib_s(PAYLOAD_BYTES * STREAM_ROUNDS, timings["gzip_file_64k_us"]),
        "gunzip_file_mib_s": throughput_mib_s(PAYLOAD_BYTES * STREAM_ROUNDS, timings["gunzip_file_us"]),
        "small_deflate_mib_s": throughput_mib_s(SMALL_PAYLOAD_BYTES * DEFLATE_ROUNDS, timings["small_deflate_us"]),
        "small_inflate_mib_s": throughput_mib_s(SMALL_PAYLOAD_BYTES * INFLATE_ROUNDS, timings["small_inflate_us"]),
        "small_gzip_mib_s": throughput_mib_s(SMALL_PAYLOAD_BYTES * GZIP_ROUNDS, timings["small_gzip_us"]),
        "small_gunzip_mib_s": throughput_mib_s(SMALL_PAYLOAD_BYTES * GZIP_ROUNDS, timings["small_gunzip_us"]),
        "zip_directory_create_mib_s": throughput_mib_s(DIRECTORY_FILES * SMALL_PAYLOAD_BYTES * DIRECTORY_ROUNDS, timings["zip_directory_create_us"]),
        "zip_directory_extract_mib_s": throughput_mib_s(DIRECTORY_FILES * SMALL_PAYLOAD_BYTES * DIRECTORY_ROUNDS, timings["zip_directory_extract_us"]),
    }

    with tempfile.TemporaryDirectory(prefix="nrq_importbench_") as import_dir:
        try:
            import_compile = measure_import_compile(compiler, Path(import_dir))
        except RuntimeError as error:
            print(str(error), file=sys.stderr)
            return 1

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
        "name": "archive_compression",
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
            "payload_bytes": PAYLOAD_BYTES,
            "payload_pattern": "byte[i] = phrase[i % len(phrase)]; phrase = 'nirqoba archive compression payload block '",
            "payload_crc32": expected_crc,
            "small_payload_bytes": SMALL_PAYLOAD_BYTES,
            "small_payload_crc32": expected_small_crc,
            "directory_rounds": DIRECTORY_ROUNDS,
            "directory_directories": 2,
            "directory_files": DIRECTORY_FILES,
            "deflate_rounds": DEFLATE_ROUNDS,
            "inflate_rounds": INFLATE_ROUNDS,
            "crc_rounds": CRC_ROUNDS,
            "gzip_rounds": GZIP_ROUNDS,
            "zip_create_rounds": ZIP_CREATE_ROUNDS,
            "zip_parse_rounds": ZIP_PARSE_ROUNDS,
            "zip_extract_rounds": ZIP_EXTRACT_ROUNDS,
            "tar_create_rounds": TAR_CREATE_ROUNDS,
            "tar_parse_rounds": TAR_PARSE_ROUNDS,
            "tar_extract_rounds": TAR_EXTRACT_ROUNDS,
            "stream_rounds": STREAM_ROUNDS,
            "stream_chunk_sizes": [4096, 65536],
        },
        "timings_us": {**timings, **{
            "zip_size_bytes": checks["zip_size"],
            "tar_size_bytes": checks["tar_size"],
            "deflate_compressed_bytes": deflate_len,
            "gzip_compressed_bytes": gzip_len,
            "gzip_file_4k_bytes": checks["gzip_file_4k_size"],
            "gzip_file_64k_bytes": checks["gzip_file_64k_size"],
            "small_deflate_compressed_bytes": small_deflate_len,
            "small_gzip_compressed_bytes": small_gzip_len,
            "zip_directory_size_bytes": checks["zip_directory_size"],
        }},
        "throughput_mib_s": derived,
        "import_compile": import_compile,
        "metrics": {**parsed, **timings, **checks},
    }
    Path(args.out).write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(json.dumps({
        "timings_us": timings,
        "throughput_mib_s": derived,
        "import_compile": import_compile,
    }, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
