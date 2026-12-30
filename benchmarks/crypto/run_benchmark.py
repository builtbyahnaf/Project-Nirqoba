#!/usr/bin/env python3
"""Run the S4 cryptography and secure-communication benchmark.

Usage:
  python benchmarks/crypto/run_benchmark.py [--compiler PATH] [--out PATH]
      [--runs N]
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import platform
import signal
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path


ROOT = Path(__file__).resolve().parent
REPO = ROOT.parents[1]


def default_compiler() -> Path:
    if sys.platform == "win32":
        return REPO / "build" / "msvc-dev" / "bin" / "nirqoba.exe"
    for build in ("linux-dev", "linux-release", "linux-merge"):
        candidate = REPO / "build" / build / "bin" / "nirqoba"
        if candidate.exists():
            return candidate
    return REPO / "build" / "linux-dev" / "bin" / "nirqoba"


def parse_metrics(lines: list[str]) -> dict[str, int]:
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


def wait_ready(process: subprocess.Popen, marker: Path, label: str) -> None:
    deadline = time.monotonic() + 20.0
    while time.monotonic() < deadline:
        if marker.exists():
            return
        code = process.poll()
        if code is not None:
            out, err = process.communicate()
            raise RuntimeError(f"{label} server exited with {code}\n{out}\n{err}")
        time.sleep(0.05)
    raise RuntimeError(f"{label} server did not become ready")


def kill_process_tree(process: subprocess.Popen) -> None:
    if sys.platform == "win32":
        try:
            subprocess.run(
                ["taskkill", "/F", "/T", "/PID", str(process.pid)],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                timeout=5,
            )
        except Exception:
            pass
        try:
            process.kill()
        except OSError:
            pass
        return
    try:
        os.killpg(process.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError, OSError):
        try:
            process.kill()
        except OSError:
            pass


def stop_process(process: subprocess.Popen | None) -> None:
    if process is None:
        return
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            pass
    if process.poll() is None:
        kill_process_tree(process)
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            pass
    else:
        kill_process_tree(process)


def derive_metrics(metrics: dict[str, int]) -> dict[str, dict[str, float | int | None]]:
    derived: dict[str, dict[str, float | int | None]] = {}
    for key, total_us in metrics.items():
        if not key.endswith("_us"):
            continue
        name = key[:-3]
        rounds = metrics.get(name + "_rounds", 0)
        byte_total = metrics.get(name + "_bytes", 0)
        if rounds <= 0:
            continue
        entry: dict[str, float | int | None] = {
            "total_us": total_us,
            "rounds": rounds,
            "bytes": byte_total,
            "ns_per_op": round(total_us * 1000.0 / rounds, 2),
            "ops_per_s": round(rounds / (total_us / 1_000_000.0), 2) if total_us > 0 else None,
            "mib_s": round(
                byte_total / (1024.0 * 1024.0) / (total_us / 1_000_000.0), 3
            )
            if byte_total > 0 and total_us > 0
            else None,
        }
        derived[name] = entry
    return derived


def main() -> int:
    parser = argparse.ArgumentParser(description="Run the S4 crypto benchmark.")
    parser.add_argument("--compiler", default=str(default_compiler()))
    parser.add_argument("--out", default=str(ROOT / "results-1.247-beta.json"))
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--timeout", type=float, default=300.0)
    args = parser.parse_args()

    compiler = Path(args.compiler)
    if not compiler.exists():
        print(f"compiler not found: {compiler}", file=sys.stderr)
        return 1
    if args.runs < 1:
        print("--runs must be at least 1", file=sys.stderr)
        return 1

    version = subprocess.run(
        [str(compiler), "--version"],
        cwd=str(REPO),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    compiler_version = version.stdout.strip() or version.stderr.strip()

    server = None
    per_run: list[dict[str, int]] = []
    with tempfile.TemporaryDirectory(prefix="nrq_cryptobench_") as temp_name:
        temp = Path(temp_name)
        ready = temp / "ready.txt"
        cert_dir = REPO / "tests" / "integration" / "fixtures" / "networking" / "certs"
        try:
            server_kwargs = {}
            if sys.platform != "win32":
                server_kwargs["start_new_session"] = True
            server = subprocess.Popen(
                [
                    sys.executable,
                    str(REPO / "tests" / "tools" / "networking" / "test_servers.py"),
                    "--cert-dir",
                    str(cert_dir),
                    "--ready-file",
                    str(ready),
                ],
                cwd=str(REPO),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
                encoding="utf-8",
                errors="replace",
                **server_kwargs,
            )
            wait_ready(server, ready, "test servers")

            out_dir = temp / "out"
            out_dir.mkdir()
            build = subprocess.run(
                [
                    str(compiler),
                    "build",
                    str(ROOT / "main.nrqba"),
                    "--module-path",
                    str(REPO / "lib" / "std"),
                    "--module-path",
                    str(REPO / "lib" / "std" / "collections"),
                    "--out-dir",
                    str(out_dir),
                    "-O2",
                ],
                cwd=str(REPO),
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
                timeout=args.timeout,
            )
            if build.returncode != 0:
                print(build.stdout)
                print(build.stderr, file=sys.stderr)
                print(f"benchmark build failed with exit code {build.returncode}", file=sys.stderr)
                return build.returncode
            executable = out_dir / ("main.exe" if sys.platform == "win32" else "main")
            if not executable.exists():
                print("benchmark executable not found", file=sys.stderr)
                return 1

            for run_index in range(args.runs + 1):
                completed = subprocess.run(
                    [str(executable)],
                    cwd=str(REPO),
                    capture_output=True,
                    text=True,
                    encoding="utf-8",
                    errors="replace",
                    timeout=args.timeout,
                )
                if completed.returncode != 0:
                    print(completed.stdout)
                    print(completed.stderr, file=sys.stderr)
                    print(f"benchmark run failed with exit code {completed.returncode}", file=sys.stderr)
                    return completed.returncode
                metrics = parse_metrics(completed.stdout.replace("\r\n", "\n").split("\n"))
                if any(name.endswith("_error") for name in metrics):
                    print(completed.stdout)
                    print("benchmark reported an error metric", file=sys.stderr)
                    return 1
                if "checksum" not in metrics:
                    print(completed.stdout)
                    print("benchmark did not finish", file=sys.stderr)
                    return 1
                if run_index == 0:
                    continue
                per_run.append(metrics)
        finally:
            stop_process(server)

    workload_names = [
        key[:-3]
        for key in per_run[0]
        if key.endswith("_us") and per_run[0].get(key[:-3] + "_rounds", 0) > 0
    ]
    summary: dict[str, dict[str, object]] = {}
    for name in workload_names:
        totals = [run[name + "_us"] for run in per_run]
        median_total = statistics.median(totals)
        rounds = per_run[0][name + "_rounds"]
        byte_total = per_run[0][name + "_bytes"]
        summary[name] = {
            "median_total_us": round(median_total, 2),
            "min_total_us": min(totals),
            "max_total_us": max(totals),
            "runs": len(totals),
            "rounds": rounds,
            "bytes": byte_total,
            "median_ns_per_op": round(median_total * 1000.0 / rounds, 2),
            "mib_s": round(
                byte_total / (1024.0 * 1024.0) / (median_total / 1_000_000.0), 3
            )
            if byte_total > 0 and median_total > 0
            else None,
        }

    result = {
        "name": "crypto-and-secure-communication",
        "milestone": "NVE S4 cryptography and secure communication (1.247-beta)",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "compiler": str(compiler.relative_to(REPO)).replace("\\", "/")
        if compiler.is_relative_to(REPO)
        else str(compiler),
        "compiler_version": compiler_version,
        "configuration": "RelWithDebInfo runtime, -O2 std benchmark program",
        "platform": sys.platform,
        "system": platform.system(),
        "release": platform.release(),
        "machine": platform.machine(),
        "processor": platform.processor(),
        "cpu_count": os.cpu_count(),
        "python": platform.python_version(),
        "methodology": {
            "program_runs": f"{args.runs} timed runs after 1 warmup; median is reported",
            "timing": "time.monotonic_us() inside the benchmark program around each loop",
            "csp": "CSPRNG timings include the std list allocation used to return bytes",
            "key_ops": "Key-bound operations use a non-exportable provider-backed key; generate_destroy includes key creation and destruction",
            "rsa": "RSASSA-PSS/SHA-256 verification of the unit-test vector (2048-bit key, salt length 32)",
            "tls": "verified TLS 1.2/1.3 handshakes and small GET /hello requests against the local test server on localhost:19443",
            "scope": "Single-host measurements for relative comparison, not a portable performance guarantee; Linux backend is unqualified",
        },
        "workloads": {
            "hash_sha256_32b": "SHA-256 one-shot over 32-byte input (20000 rounds)",
            "hash_sha256_1mib": "SHA-256 one-shot over 1 MiB input (20 rounds)",
            "hash_sha256_stream_64k_x16": "incremental SHA-256 over sixteen 64 KiB chunks (20 rounds)",
            "hmac_sha256_32b": "HMAC-SHA256 with 32-byte key and 32-byte message (20000 rounds)",
            "hmac_sha256_64k": "HMAC-SHA256 with 32-byte key and 64 KiB message (200 rounds)",
            "hkdf_sha256_32out": "HKDF-SHA256 32-byte output (10000 rounds)",
            "hkdf_sha256_4096out": "HKDF-SHA256 4096-byte output (500 rounds)",
            "aead_seal_32b": "AES-256-GCM seal of 32-byte plaintext with 16-byte AAD (20000 rounds)",
            "aead_open_32b": "AES-256-GCM open of 32-byte ciphertext with 16-byte AAD (20000 rounds)",
            "aead_seal_64k": "AES-256-GCM seal of 64 KiB plaintext (100 rounds)",
            "aead_open_64k": "AES-256-GCM open of 64 KiB ciphertext (100 rounds)",
            "csprng_32b": "CSPRNG 32 bytes per call including list allocation (5000 rounds)",
            "csprng_4096b": "CSPRNG 4096 bytes per call including list allocation (500 rounds)",
            "key_hmac_sha256_32b": "key-bound HMAC-SHA256 with non-exportable key (20000 rounds)",
            "key_aead_seal_32b": "key-bound AES-256-GCM seal with non-exportable key (10000 rounds)",
            "key_generate_destroy": "provider key generation and destruction (1000 rounds)",
            "rsa_pss_verify": "RSA-PSS/SHA-256 signature verification (200 rounds)",
            "tls_handshake": "verified TLS handshake and close (20 rounds)",
            "tls_small_request": "verified TLS handshake, small GET /hello and close (10 rounds)",
        },
        "summary": summary,
        "per_run_metrics": per_run,
    }
    Path(args.out).write_text(
        json.dumps(result, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
